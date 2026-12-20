\page about About

idol is a C++ framework and command-line interface designed to simplify the modeling and solution of optimization problems. 
It is intended for researchers and practitioners in mathematical optimization, operations research and related fields.

## How to cite

If you are using idol in your research, please, cite us with the following bib entry.

```cpp
@misc{idol,
  author       = {Lefebvre, Henri},
  title        = {idol: a {C++} Framework and a Command-Line Interface for Optimization},
  year         = {2025},
  howpublished = {GitHub},
  url          = {https://hlefebvr.github.io/idol/}
}
```

Do not hesitate to add the `urldate` field to this bib entry with the date you have visited the website.

## Third Party Tools

The published `idol_cl` packages bundle MibS and CMR. Other integrations depend on the build and installed software:

- <a href="https://github.com/coin-or/MibS" target="_blank">MibS</a> and its dependencies, the mixed-integer bilevel optimization solver (published under the Eclipse Public License - v2.0);
- <a href="https://github.com/discopt/cmr">CMR</a>, used to recognize totally unimodular uncertainty sets (published under the MIT License);
- <a href="https://github.com/shaowei-cai-group/Local-MIP">Local-MIP</a>, an optional local-search solver for mixed-integer programming (published under the MIT License);
- <a href="https://beers-solver.com/">BEERS</a>, an optional bilevel solver loaded at runtime;
- <a href="https://www.scipopt.org/">SCIP</a>, an optional mixed-integer optimization solver.

## License

idol is published under the GNU General Public License (GPL) Version 3, 29 June 2007. This license allows you to freely use, modify, and distribute the software, provided that any derivative works are also shared under the same license. It ensures that idol and any modifications remain open and freely available to the community while giving users the freedom to study and improve the code.

## Author

Henri Lefebvre, 
LIRMM, CNRS, Université de Montpellier, France

<a href="mailto:henri.lefebvre@cnrs.fr">henri.lefebvre@cnrs.fr</a>
•
<a href="https://henrilefebvre.com" target="_blank">henrilefebvre.com</a>

## AI disclosure

From September 2022 until August 2026, idol was developed entirely by humans, without generative AI.

Since August 2026, AI-assisted coding tools have supported development, documentation, testing and maintenance.
Mathematical foundations, architectural decisions and scientific direction remain under human supervision.
Independent computational experiments are intended to assess algorithm correctness and performance.

