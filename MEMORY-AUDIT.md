# Memory audit (TODO 13)

**Scope.** `lib/src` and `lib/include`. Focus: outright bugs (leaks,
UB, missing cleanup, exception-unsafe ownership), and structural waste
(oversized vectors, heap-allocated small values, container choices with
per-element overhead). Performance is called out but never traded against
correctness.

**Not in scope.** Solver-specific memory managed by the backend (CPLEX
env, Gurobi env, GLPK problem), which already have RAII wrappers in the
Cplex/Gurobi/GLPK adapters.

Each finding is labelled by severity:
- **[bug]** — concrete correctness issue, fix soon.
- **[growth]** — memory can grow unexpectedly under long runs.
- **[waste]** — not a bug, but allocates more than needed.
- **[api]** — surprising ownership / signature, invites caller mistakes.

---

## Bugs

### B1 [bug] `BranchAndBound::submit_heuristic_solution` leaks `t_info` on exception
`lib/include/idol/mixed-integer/optimizers/branch-and-bound/Optimizers_BranchAndBound.h:495–527`

```cpp
void submit_heuristic_solution(NodeInfoT* t_info) {
    if (!is_original_feasible(t_info->primal_solution())) {
        delete t_info; return;
    }
    t_info->primal_solution().set_objective_value(...);         // can throw
    m_presolve.forward_primal(t_info->primal_solution());        // can throw
    auto t_node = Node<NodeInfoT>::create_detached_node(t_info); // only here ownership moves
    ...
}
```

`Node::create_detached_node` takes ownership via `shared_ptr`, but any
throw in the two preceding lines leaks `t_info`. The lazy-cut registry
check also returns without transferring ownership.

**Fix.** Take ownership at the function boundary:

```cpp
void submit_heuristic_solution(std::unique_ptr<NodeInfoT> t_info) {
    if (!is_original_feasible(t_info->primal_solution())) return;
    t_info->primal_solution().set_objective_value(...);
    m_presolve.forward_primal(t_info->primal_solution());
    auto t_node = Node<NodeInfoT>::create_detached_node(t_info.release());
    ...
}
```

Callers (`IntegerMaster::operator()` in `IntegerMaster.h`) submit via
`new NodeInfoT()`; they would pass a `std::unique_ptr` instead. No
behaviour change on the happy path.

### B2 [bug] `impl::MibSFromAPI` ctor leaks if second `new` throws
`lib/src/bilevel/optimizers/wrappers/MibS/impl_MibSFromAPI.cpp:52–65`

```cpp
: m_mibs(new IdolMibSModel(...)),
  m_osi_solver(new OsiClpSolverInterface())    // if this throws, m_mibs leaks
```

The members are `void*` (opaque to callers), so the fix can't be a
`unique_ptr<void>`. Minimal fix: default-initialise to `nullptr` and
allocate inside the body with a `try`-wrapper, or put an explicit
`try { ... } catch { delete m_mibs; throw; }` in the body.

Same shape in `impl_MibSFromFile.cpp`.

### B3 [bug] `idol::Optional<T>` is silently non-assignable
`lib/include/idol/general/utils/Optional.h`

The user-declared move ctor at line 20 implicitly deletes both
`operator=(const Optional&)` and `operator=(Optional&&)`. Only
`operator=(T)` variants exist, so:

```cpp
Optional<Foo> a(x);
Optional<Foo> b;
b = a;              // ERROR: implicitly deleted
```

Classes holding an `Optional<T>` member inherit the deletion. This is
why `Versions<T>` is `operator=(const Versions&) = delete`.

**Fix.** Explicitly define assignment operators (they exist elsewhere
for compile-time safety). The copy-assign must deep-copy the pointee; the
move-assign should swap and null out the source. This is noisy but the
default `= delete`'d state is a footgun:

```cpp
Optional& operator=(const Optional& other) {
    if (this == &other) return *this;
    delete m_value;
    m_value = other.m_value ? new T(*other.m_value) : nullptr;
    return *this;
}
Optional& operator=(Optional&& other) noexcept {
    std::swap(m_value, other.m_value);
    return *this;
}
```

Even better: see W1 below — replacing `idol::Optional<T>` by
`std::optional<T>` wherever `T` is complete sidesteps the issue entirely.

### B4 [bug] `Node::create_detached_node` ID narrowing
`lib/include/idol/mixed-integer/optimizers/branch-and-bound/nodes/Node.h:43`

```cpp
static Node<NodeInfoT> create_detached_node(NodeInfoT* t_ptr_to_info) {
    return Node<NodeInfoT>(t_ptr_to_info, -1);     // -1 narrows to UINT_MAX
}
```

The ID collides with the root node's id if more than `UINT_MAX - 1`
nodes are created. Not a leak but a correctness trap for anything that
compares node ids. Prefer `std::numeric_limits<unsigned int>::max()` as
an explicit `Detached` sentinel or make the field a `std::optional<unsigned int>`.

---

## Growth concerns

### G1 [growth] `GeneratorPool<KeyT, ValueT>` is a `std::list`
`lib/include/idol/general/utils/GeneratorPool.h:18`

`std::list<std::pair<Var, PrimalPoint>>` for every sub-problem's column
pool. On typical 64-bit `libstdc++`:

- per-node overhead: 2 pointers (16 B) + allocation header (~16 B) = ~32 B per column entry on top of the pair.
- cache locality: nil — each pool entry is an individual heap allocation.

Each `PrimalPoint` owns a `SparseVector` which in turn owns a hash map
(`std::unordered_map`, `robin_hood::unordered_map`, or `tsl::sparse_map`
depending on build) of per-variable doubles. For a sub-problem with 1 000
columns kept alive and 50 non-zeroes each, the list overhead alone is
~32 KB per sub-problem on top of the hash-map load.

**Fix / performance trade-off.** `std::list` was chosen for O(1) mid-list
erase (`pool_clean_up` removes individual columns during CG). Three
options, in order of invasiveness:

1. Switch to `std::vector<std::pair<Var, PrimalPoint>>` and use the
   erase-remove idiom in `clean_up`. O(N) per clean-up instead of O(k)
   (k = number of removed columns), but clean-ups are rare and the list
   iteration cost is amortised over them; probably a net win.
2. Keep `std::list` but allocate nodes from a bump-arena per sub-problem
   (`std::pmr::monotonic_buffer_resource`). Zero semantics change.
3. Switch to `std::deque<std::pair<...>>` — no per-element overhead,
   mid-deque erase is O(N) same as vector, cache-friendly.

Pick (1) unless iteration order after clean-up turns out to matter for
reproducibility (I don't think it does — pricing just iterates).

### G2 [growth] `Versions<T>::s_buffer_size = 10` over-reserve
`lib/include/idol/mixed-integer/modeling/objects/Versions.h:28,91`

```cpp
if (m_versions.size() <= index) {
    m_versions.resize(index + s_buffer_size);   // over-reserves by 10 slots every time
}
```

Every `Var` and every `Ctr` carries its own `Versions<T>`. If an `Env`
has created `N` models and the user has `V` variables, the total extra
slot count is up to `10 * V`. Each slot is an `Optional<VersionT>` =
`T*` = 8 bytes empty, 8 bytes + heap-allocated `T` when present.

**Fix.** Use amortised doubling:

```cpp
if (m_versions.size() <= index) {
    m_versions.resize(std::max<unsigned int>(index + 1, 2 * m_versions.size()));
}
```

Same O(log N) amortised cost, no gratuitous ×10 constant.

### G3 [growth] `Env::m_free_ids` is `std::list<unsigned int>`
`lib/include/idol/mixed-integer/modeling/objects/Env.h:39`

`std::list<unsigned int>` for a recycled-id pool is pure overhead —
each 4-byte id costs ~24 B of list node. For an Env churning through
many short-lived models, this grows unbounded. `std::vector<unsigned int>`
used as a stack (push_back / pop_back) gives the same free-id recycling
semantics with 4 B per id and cache-local access.

### G4 [growth] `Node<T>` holds `shared_ptr<Node<T>> m_parent`
`lib/include/idol/mixed-integer/optimizers/branch-and-bound/nodes/Node.h:23`

Every alive B&B node holds a `shared_ptr` chain back to the root. On a
depth-D tree this is D ref-counted parents per leaf — the atomic
increment/decrement cost is paid on every Node copy, plus memory for the
chain.

The parent chain appears used only for callbacks that want to walk
ancestry — worth confirming. If not used, change to a plain pointer or
drop entirely; if used, keep but consider `std::weak_ptr` on the chain
to avoid cyclic-ownership risks if someone ever adds children-side
pointers.

---

## Waste

### W1 [waste] `idol::Optional<T>` heap-allocates when `std::optional<T>` wouldn't
`lib/include/idol/general/utils/Optional.h`

Usages:
- `Versions<T>::m_versions` → `std::vector<Optional<T>>` with
  `T = VarVersion` / `CtrVersion`. Both are complete at that include
  point (through `impl_Annotation.h` and friends).
- `CriticalValueColumnAndConstraintGeneration/Formulation.h` →
  `Optional<Ctr>` — `Ctr` is complete.

In both cases `std::optional<T>` would store `T` inline. For `VarVersion`
(~5 doubles + a few ints, ~48 B), `Optional<VarVersion>` on 64-bit costs
`sizeof(void*) + sizeof(VarVersion) + allocation-header` ≈ 8 + 48 + 16 = 72 B
versus `std::optional<VarVersion>` ≈ 56 B, and skips the per-slot heap
allocation entirely.

**Fix.** Replace `Optional<T>` with `std::optional<T>` at the call
sites. If there's a current user whose T is incomplete at the include
point, keep `idol::Optional` only there and name it `PimplOptional` to
make the intent explicit. If nobody uses it that way, delete the class.

This also removes bug **B3**.

### W2 [waste] `OsiIdolSolverInterface` matrix cache manual delete
`lib/src/mixed-integer/optimizers/wrappers/Osi/OsiIdolSolverInterface.cpp:668–669,732,830`

```cpp
delete m_matrix_by_col; m_matrix_by_col = nullptr;
delete m_matrix_by_row; m_matrix_by_row = nullptr;
```

Repeated manual delete/null pattern. Not a bug (the sites are reliable
enough), but `std::unique_ptr<CoinPackedMatrix>` would make the ownership
contract local and self-documenting.

### W3 [waste] `std::unique_ptr<OptimizerFactory>` with naked `clone()` everywhere
`lib/include/idol/general/optimizers/OptimizerFactory.h` + all `with_*`
callers.

Many `with_*(const FooFactory&)` methods do `m_foo.reset(t_foo.clone())`.
This is deliberate (factory configs are copy-polymorphic) and not a leak,
but every factory carries its own clone method. Since this isn't going
to change, it just deserves a one-liner doc note somewhere so new wrapper
authors aren't surprised.

---

## API footguns (no leak, but invite one)

### A1 [api] `submit_heuristic_solution(NodeInfoT*)` takes ownership silently
Same site as B1. The pointer-based signature says nothing about
ownership. `std::unique_ptr<NodeInfoT>` would make the contract explicit
and inline-fix B1.

### A2 [api] `OptimizerFactory::operator()(const Model&)` returns a raw `Optimizer*`
`lib/include/idol/general/optimizers/OptimizerFactory.h`

Every subclass overrides `create(const Model&) → Optimizer*` or
`operator() → Optimizer*`. The only caller that matters is
`Model::use(factory)` which immediately wraps the pointer in a
`unique_ptr`. Any intermediate code that catches the return and forgets
to dispose of it will leak.

Changing the signature to `std::unique_ptr<Optimizer>` is a PUBLIC API
break but it's the right move for clarity. Alternative: keep the raw
pointer return but adorn each `create` / `operator()` with
`[[nodiscard]]` so the leak is at least loud at the call site.

---

## Prioritised action list

| # | Change | Effort | Risk | Expected benefit |
|---|---|---|---|---|
| 1 | B1 fix (`submit_heuristic_solution` ownership) | 15 min | low | plugs real leak |
| 2 | B2 fix (MibS ctor exception safety) | 15 min | low | plugs real leak |
| 3 | W1 — replace `idol::Optional<T>` by `std::optional<T>` where T is complete | 1 h | low (compile-time catches breakage) | per-variable memory saved, fixes B3 |
| 4 | G2 fix (`Versions` buffer-size → doubling) | 10 min | zero | linear memory saved per `Env` |
| 5 | G3 fix (`m_free_ids` → `std::vector`) | 10 min | zero | small per-Env saving |
| 6 | G1 — `GeneratorPool` → `std::vector`/`std::deque` | 1 h + a bench | low–medium | large memory saving on long B&P runs |
| 7 | G4 — audit `Node::m_parent` usage, drop if unused | 30 min | low | per-node refcount cost removed |
| 8 | B4 — explicit sentinel for detached node ID | 10 min | zero | correctness |
| 9 | A1, A2 — tighten ownership signatures (unique_ptr) | 1 h | API break | prevents future leaks |

Items 1–5 are safe quick wins. 6 is the biggest possible saving under
the benchmark workload but should be measured before/after. 9 is an API
break and worth batching with a minor-version bump.

I did not change any code during the audit.
