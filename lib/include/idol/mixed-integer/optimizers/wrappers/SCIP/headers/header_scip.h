/*
 * Trimmed declarations of the C API of SCIP (https://scipopt.org), sufficient for idol's SCIP wrapper, which loads
 * SCIP dynamically at run time. Types, enumeration values and signatures are those of SCIP 10.
 *
 * SCIP is distributed under the Apache License, Version 2.0:
 *
 *     Copyright (c) 2002-2025 Zuse Institute Berlin (ZIB)
 *
 *     Licensed under the Apache License, Version 2.0 (the "License"); you may not use this file except in
 *     compliance with the License. You may obtain a copy of the License at
 *
 *         http://www.apache.org/licenses/LICENSE-2.0
 *
 *     Unless required by applicable law or agreed to in writing, software distributed under the License is
 *     distributed on an "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. See
 *     the License for the specific language governing permissions and limitations under the License.
 */

#ifndef IDOL_HEADER_SCIP_H
#define IDOL_HEADER_SCIP_H

#ifdef __cplusplus
extern "C" {
#endif

/* ---- basic types (def.h) ---- */
#define SCIP_Bool unsigned int
#define SCIP_Longint long long
#define SCIP_Real double
#define SCIP_TRUE 1
#define SCIP_FALSE 0

/* ---- opaque structures ---- */
typedef struct Scip SCIP;
typedef struct SCIP_Var SCIP_VAR;
typedef struct SCIP_Cons SCIP_CONS;
typedef struct SCIP_Conshdlr SCIP_CONSHDLR;
typedef struct SCIP_ConshdlrData SCIP_CONSHDLRDATA;
typedef struct SCIP_Sepa SCIP_SEPA;
typedef struct SCIP_SepaData SCIP_SEPADATA;
typedef struct SCIP_Sol SCIP_SOL;
typedef struct SCIP_Heur SCIP_HEUR;
typedef struct SCIP_Messagehdlr SCIP_MESSAGEHDLR;
typedef struct SCIP_LPi SCIP_LPI;

/* LP interface (lpi/type_lpi.h) */
typedef enum SCIP_ObjSen {
    SCIP_OBJSEN_MAXIMIZE = -1,
    SCIP_OBJSEN_MINIMIZE = +1
} SCIP_OBJSEN;

enum SCIP_BaseStat {
    SCIP_BASESTAT_LOWER = 0,
    SCIP_BASESTAT_BASIC = 1,
    SCIP_BASESTAT_UPPER = 2,
    SCIP_BASESTAT_ZERO = 3
};

typedef enum SCIP_LPParam {
    SCIP_LPPAR_FROMSCRATCH = 0,
    SCIP_LPPAR_PRESOLVING = 3,
    SCIP_LPPAR_LPINFO = 5,
    SCIP_LPPAR_FEASTOL = 6,
    SCIP_LPPAR_DUALFEASTOL = 7,
    SCIP_LPPAR_LPTILIM = 11,
    SCIP_LPPAR_THREADS = 14
} SCIP_LPPARAM;

/* ---- enumerations ---- */
enum SCIP_Retcode { SCIP_OKAY = 1, SCIP_ERROR = 0 };
typedef enum SCIP_Retcode SCIP_RETCODE;

enum SCIP_Vartype {
    SCIP_VARTYPE_BINARY = 0,
    SCIP_VARTYPE_INTEGER = 1,
    SCIP_VARTYPE_CONTINUOUS = 3
};
typedef enum SCIP_Vartype SCIP_VARTYPE;

enum SCIP_LockType { SCIP_LOCKTYPE_MODEL = 0, SCIP_LOCKTYPE_CONFLICT = 1 };
typedef enum SCIP_LockType SCIP_LOCKTYPE;

enum SCIP_Objsense { SCIP_OBJSENSE_MAXIMIZE = -1, SCIP_OBJSENSE_MINIMIZE = +1 };
typedef enum SCIP_Objsense SCIP_OBJSENSE;

enum SCIP_ParamSetting {
    SCIP_PARAMSETTING_DEFAULT = 0,
    SCIP_PARAMSETTING_AGGRESSIVE = 1,
    SCIP_PARAMSETTING_FAST = 2,
    SCIP_PARAMSETTING_OFF = 3
};
typedef enum SCIP_ParamSetting SCIP_PARAMSETTING;

enum SCIP_Status {
    SCIP_STATUS_UNKNOWN = 0,
    SCIP_STATUS_OPTIMAL = 1,
    SCIP_STATUS_INFEASIBLE = 2,
    SCIP_STATUS_UNBOUNDED = 3,
    SCIP_STATUS_INFORUNBD = 4,
    SCIP_STATUS_USERINTERRUPT = 10,
    SCIP_STATUS_TERMINATE = 11,
    SCIP_STATUS_NODELIMIT = 20,
    SCIP_STATUS_TOTALNODELIMIT = 21,
    SCIP_STATUS_STALLNODELIMIT = 22,
    SCIP_STATUS_TIMELIMIT = 23,
    SCIP_STATUS_MEMLIMIT = 24,
    SCIP_STATUS_GAPLIMIT = 25,
    SCIP_STATUS_PRIMALLIMIT = 26,
    SCIP_STATUS_DUALLIMIT = 27,
    SCIP_STATUS_SOLLIMIT = 28,
    SCIP_STATUS_BESTSOLLIMIT = 29,
    SCIP_STATUS_RESTARTLIMIT = 30
};
typedef enum SCIP_Status SCIP_STATUS;

enum SCIP_Stage {
    SCIP_STAGE_INIT = 0,
    SCIP_STAGE_PROBLEM = 1,
    SCIP_STAGE_TRANSFORMING = 2,
    SCIP_STAGE_TRANSFORMED = 3,
    SCIP_STAGE_INITPRESOLVE = 4,
    SCIP_STAGE_PRESOLVING = 5,
    SCIP_STAGE_EXITPRESOLVE = 6,
    SCIP_STAGE_PRESOLVED = 7,
    SCIP_STAGE_INITSOLVE = 8,
    SCIP_STAGE_SOLVING = 9,
    SCIP_STAGE_SOLVED = 10,
    SCIP_STAGE_EXITSOLVE = 11,
    SCIP_STAGE_FREETRANS = 12,
    SCIP_STAGE_FREE = 13
};
typedef enum SCIP_Stage SCIP_STAGE;

enum SCIP_Result {
    SCIP_DIDNOTRUN = 1,
    SCIP_DELAYED = 2,
    SCIP_DIDNOTFIND = 3,
    SCIP_FEASIBLE = 4,
    SCIP_INFEASIBLE = 5,
    SCIP_UNBOUNDED = 6,
    SCIP_CUTOFF = 7,
    SCIP_SEPARATED = 8,
    SCIP_NEWROUND = 9,
    SCIP_REDUCEDDOM = 10,
    SCIP_CONSADDED = 11,
    SCIP_CONSCHANGED = 12,
    SCIP_BRANCHED = 13,
    SCIP_SOLVELP = 14,
    SCIP_FOUNDSOL = 15,
    SCIP_SUSPENDED = 16,
    SCIP_SUCCESS = 17,
    SCIP_DELAYNODE = 18
};
typedef enum SCIP_Result SCIP_RESULT;

/* ---- callback signatures ---- */
#define SCIP_DECL_CONSENFOLP(x) SCIP_RETCODE x (SCIP* scip, SCIP_CONSHDLR* conshdlr, SCIP_CONS** conss, int nconss, \
    int nusefulconss, SCIP_Bool solinfeasible, SCIP_RESULT* result)
#define SCIP_DECL_CONSENFOPS(x) SCIP_RETCODE x (SCIP* scip, SCIP_CONSHDLR* conshdlr, SCIP_CONS** conss, int nconss, \
    int nusefulconss, SCIP_Bool solinfeasible, SCIP_Bool objinfeasible, SCIP_RESULT* result)
#define SCIP_DECL_CONSCHECK(x) SCIP_RETCODE x (SCIP* scip, SCIP_CONSHDLR* conshdlr, SCIP_CONS** conss, int nconss, \
    SCIP_SOL* sol, SCIP_Bool checkintegrality, SCIP_Bool checklprows, SCIP_Bool printreason, SCIP_Bool completely, \
    SCIP_RESULT* result)
#define SCIP_DECL_CONSLOCK(x) SCIP_RETCODE x (SCIP* scip, SCIP_CONSHDLR* conshdlr, SCIP_CONS* cons, \
    SCIP_LOCKTYPE locktype, int nlockspos, int nlocksneg)
#define SCIP_DECL_SEPAEXECLP(x) SCIP_RETCODE x (SCIP* scip, SCIP_SEPA* sepa, SCIP_RESULT* result, SCIP_Bool allowlocal, \
    int depth)
#define SCIP_DECL_SEPAEXECSOL(x) SCIP_RETCODE x (SCIP* scip, SCIP_SEPA* sepa, SCIP_SOL* sol, SCIP_RESULT* result, \
    SCIP_Bool allowlocal, int depth)

/* ---- general (scip_general.h, scip_numerics.h, scip_message.h, scip_timing.h) ---- */
SCIP_RETCODE SCIPcreate(SCIP** scip);
SCIP_RETCODE SCIPfree(SCIP** scip);
int SCIPmajorVersion(void);
int SCIPminorVersion(void);
int SCIPtechVersion(void);
SCIP_STATUS SCIPgetStatus(SCIP* scip);
SCIP_STAGE SCIPgetStage(SCIP* scip);
SCIP_Real SCIPinfinity(SCIP* scip);
void SCIPsetMessagehdlrQuiet(SCIP* scip, SCIP_Bool quiet);
SCIP_Real SCIPgetSolvingTime(SCIP* scip);

/* ---- plugins (scipdefplugins.h) ---- */
SCIP_RETCODE SCIPincludeDefaultPlugins(SCIP* scip);

/* ---- problem (scip_prob.h) ---- */
SCIP_RETCODE SCIPcreateProbBasic(SCIP* scip, const char* name);
SCIP_RETCODE SCIPsetObjsense(SCIP* scip, SCIP_OBJSENSE objsense);
SCIP_RETCODE SCIPaddOrigObjoffset(SCIP* scip, SCIP_Real addval);
SCIP_Real SCIPgetOrigObjoffset(SCIP* scip);
SCIP_RETCODE SCIPaddVar(SCIP* scip, SCIP_VAR* var);
SCIP_RETCODE SCIPdelVar(SCIP* scip, SCIP_VAR* var, SCIP_Bool* deleted);
SCIP_VAR** SCIPgetVars(SCIP* scip);
int SCIPgetNVars(SCIP* scip);
SCIP_RETCODE SCIPaddCons(SCIP* scip, SCIP_CONS* cons);
SCIP_RETCODE SCIPdelCons(SCIP* scip, SCIP_CONS* cons);
SCIP_RETCODE SCIPwriteOrigProblem(SCIP* scip, const char* filename, const char* extension, SCIP_Bool genericnames);

/* ---- variables (scip_var.h) ---- */
SCIP_RETCODE SCIPcreateVarBasic(SCIP* scip, SCIP_VAR** var, const char* name, SCIP_Real lb, SCIP_Real ub, SCIP_Real obj,
                                SCIP_VARTYPE vartype);
SCIP_RETCODE SCIPreleaseVar(SCIP* scip, SCIP_VAR** var);
SCIP_RETCODE SCIPchgVarLb(SCIP* scip, SCIP_VAR* var, SCIP_Real newbound);
SCIP_RETCODE SCIPchgVarUb(SCIP* scip, SCIP_VAR* var, SCIP_Real newbound);
SCIP_RETCODE SCIPchgVarObj(SCIP* scip, SCIP_VAR* var, SCIP_Real newobj);
SCIP_RETCODE SCIPchgVarType(SCIP* scip, SCIP_VAR* var, SCIP_VARTYPE vartype, SCIP_Bool* infeasible);
SCIP_RETCODE SCIPgetTransformedVar(SCIP* scip, SCIP_VAR* var, SCIP_VAR** transvar);
SCIP_RETCODE SCIPaddVarLocksType(SCIP* scip, SCIP_VAR* var, SCIP_LOCKTYPE locktype, int nlocksdown, int nlocksup);

/* ---- constraints (scip_cons.h, cons_linear.h, cons_nonlinear.h, cons_sos1.h, cons_sos2.h) ---- */
SCIP_RETCODE SCIPreleaseCons(SCIP* scip, SCIP_CONS** cons);
SCIP_RETCODE SCIPcreateConsBasicLinear(SCIP* scip, SCIP_CONS** cons, const char* name, int nvars, SCIP_VAR** vars,
                                       SCIP_Real* vals, SCIP_Real lhs, SCIP_Real rhs);
SCIP_RETCODE SCIPcreateConsLinear(SCIP* scip, SCIP_CONS** cons, const char* name, int nvars, SCIP_VAR** vars,
                                  SCIP_Real* vals, SCIP_Real lhs, SCIP_Real rhs, SCIP_Bool initial, SCIP_Bool separate,
                                  SCIP_Bool enforce, SCIP_Bool check, SCIP_Bool propagate, SCIP_Bool local,
                                  SCIP_Bool modifiable, SCIP_Bool dynamic, SCIP_Bool removable,
                                  SCIP_Bool stickingatnode);
SCIP_RETCODE SCIPaddCoefLinear(SCIP* scip, SCIP_CONS* cons, SCIP_VAR* var, SCIP_Real val);
SCIP_RETCODE SCIPchgCoefLinear(SCIP* scip, SCIP_CONS* cons, SCIP_VAR* var, SCIP_Real val);
SCIP_RETCODE SCIPchgLhsLinear(SCIP* scip, SCIP_CONS* cons, SCIP_Real lhs);
SCIP_RETCODE SCIPchgRhsLinear(SCIP* scip, SCIP_CONS* cons, SCIP_Real rhs);
SCIP_RETCODE SCIPcreateConsBasicQuadraticNonlinear(SCIP* scip, SCIP_CONS** cons, const char* name, int nlinvars,
                                                   SCIP_VAR** linvars, SCIP_Real* lincoefs, int nquadterms,
                                                   SCIP_VAR** quadvars1, SCIP_VAR** quadvars2, SCIP_Real* quadcoefs,
                                                   SCIP_Real lhs, SCIP_Real rhs);
SCIP_RETCODE SCIPcreateConsBasicSOS1(SCIP* scip, SCIP_CONS** cons, const char* name, int nvars, SCIP_VAR** vars,
                                     SCIP_Real* weights);
SCIP_RETCODE SCIPcreateConsBasicSOS2(SCIP* scip, SCIP_CONS** cons, const char* name, int nvars, SCIP_VAR** vars,
                                     SCIP_Real* weights);
SCIP_RETCODE SCIPincludeConshdlrBasic(SCIP* scip, SCIP_CONSHDLR** conshdlrptr, const char* name, const char* desc,
                                      int enfopriority, int chckpriority, int eagerfreq, SCIP_Bool needscons,
                                      SCIP_DECL_CONSENFOLP((*consenfolp)), SCIP_DECL_CONSENFOPS((*consenfops)),
                                      SCIP_DECL_CONSCHECK((*conscheck)), SCIP_DECL_CONSLOCK((*conslock)),
                                      SCIP_CONSHDLRDATA* conshdlrdata);
SCIP_CONSHDLRDATA* SCIPconshdlrGetData(SCIP_CONSHDLR* conshdlr);

/* ---- separators (scip_sepa.h, pub_sepa.h) ---- */
SCIP_RETCODE SCIPincludeSepaBasic(SCIP* scip, SCIP_SEPA** sepa, const char* name, const char* desc, int priority,
                                  int freq, SCIP_Real maxbounddist, SCIP_Bool usessubscip, SCIP_Bool delay,
                                  SCIP_DECL_SEPAEXECLP((*sepaexeclp)), SCIP_DECL_SEPAEXECSOL((*sepaexecsol)),
                                  SCIP_SEPADATA* sepadata);
SCIP_SEPADATA* SCIPsepaGetData(SCIP_SEPA* sepa);

/* ---- solving and solutions (scip_solve.h, scip_sol.h, scip_solvingstats.h) ---- */
SCIP_RETCODE SCIPsolve(SCIP* scip);
SCIP_RETCODE SCIPfreeTransform(SCIP* scip);
SCIP_RETCODE SCIPinterruptSolve(SCIP* scip);
SCIP_Real SCIPgetPrimalbound(SCIP* scip);
SCIP_Real SCIPgetDualbound(SCIP* scip);
SCIP_Longint SCIPgetNNodes(SCIP* scip);
SCIP_SOL* SCIPgetBestSol(SCIP* scip);
int SCIPgetNSols(SCIP* scip);
SCIP_SOL** SCIPgetSols(SCIP* scip);
SCIP_Real SCIPgetSolVal(SCIP* scip, SCIP_SOL* sol, SCIP_VAR* var);
SCIP_Real SCIPgetSolOrigObj(SCIP* scip, SCIP_SOL* sol);
SCIP_Bool SCIPhasPrimalRay(SCIP* scip);
SCIP_Real SCIPgetPrimalRayVal(SCIP* scip, SCIP_VAR* var);
SCIP_RETCODE SCIPcreateOrigSol(SCIP* scip, SCIP_SOL** sol, SCIP_HEUR* heur);
SCIP_RETCODE SCIPsetSolVal(SCIP* scip, SCIP_SOL* sol, SCIP_VAR* var, SCIP_Real val);
SCIP_RETCODE SCIPtrySolFree(SCIP* scip, SCIP_SOL** sol, SCIP_Bool printreason, SCIP_Bool completely,
                            SCIP_Bool checkbounds, SCIP_Bool checkintegrality, SCIP_Bool checklprows,
                            SCIP_Bool* stored);

/* ---- parameters (scip_param.h) ---- */
SCIP_RETCODE SCIPsetRealParam(SCIP* scip, const char* name, SCIP_Real value);
SCIP_RETCODE SCIPsetIntParam(SCIP* scip, const char* name, int value);
SCIP_RETCODE SCIPsetBoolParam(SCIP* scip, const char* name, SCIP_Bool value);
SCIP_RETCODE SCIPsetLongintParam(SCIP* scip, const char* name, SCIP_Longint value);
SCIP_RETCODE SCIPsetPresolving(SCIP* scip, SCIP_PARAMSETTING paramsetting, SCIP_Bool quiet);

/* ---- message handler (scip_message.h) ---- */
SCIP_MESSAGEHDLR* SCIPgetMessagehdlr(SCIP* scip);

/* ---- LP interface (lpi/lpi.h) ---- */
SCIP_RETCODE SCIPlpiCreate(SCIP_LPI** lpi, SCIP_MESSAGEHDLR* messagehdlr, const char* name, SCIP_OBJSEN objsen);
SCIP_RETCODE SCIPlpiFree(SCIP_LPI** lpi);
SCIP_RETCODE SCIPlpiAddCols(SCIP_LPI* lpi, int ncols, const SCIP_Real* obj, const SCIP_Real* lb, const SCIP_Real* ub,
                            char** colnames, int nnonz, const int* beg, const int* ind, const SCIP_Real* val);
SCIP_RETCODE SCIPlpiAddRows(SCIP_LPI* lpi, int nrows, const SCIP_Real* lhs, const SCIP_Real* rhs, char** rownames,
                            int nnonz, const int* beg, const int* ind, const SCIP_Real* val);
SCIP_RETCODE SCIPlpiDelCols(SCIP_LPI* lpi, int firstcol, int lastcol);
SCIP_RETCODE SCIPlpiDelRows(SCIP_LPI* lpi, int firstrow, int lastrow);
SCIP_RETCODE SCIPlpiChgBounds(SCIP_LPI* lpi, int ncols, const int* ind, const SCIP_Real* lb, const SCIP_Real* ub);
SCIP_RETCODE SCIPlpiChgSides(SCIP_LPI* lpi, int nrows, const int* ind, const SCIP_Real* lhs, const SCIP_Real* rhs);
SCIP_RETCODE SCIPlpiChgCoef(SCIP_LPI* lpi, int row, int col, SCIP_Real newval);
SCIP_RETCODE SCIPlpiChgObj(SCIP_LPI* lpi, int ncols, const int* ind, const SCIP_Real* obj);
SCIP_RETCODE SCIPlpiGetNCols(SCIP_LPI* lpi, int* ncols);
SCIP_RETCODE SCIPlpiGetNRows(SCIP_LPI* lpi, int* nrows);
SCIP_RETCODE SCIPlpiSolvePrimal(SCIP_LPI* lpi);
SCIP_RETCODE SCIPlpiSolveDual(SCIP_LPI* lpi);
SCIP_Bool SCIPlpiIsOptimal(SCIP_LPI* lpi);
SCIP_Bool SCIPlpiIsPrimalFeasible(SCIP_LPI* lpi);
SCIP_Bool SCIPlpiIsPrimalInfeasible(SCIP_LPI* lpi);
SCIP_Bool SCIPlpiIsPrimalUnbounded(SCIP_LPI* lpi);
SCIP_Bool SCIPlpiIsDualInfeasible(SCIP_LPI* lpi);
SCIP_Bool SCIPlpiExistsPrimalRay(SCIP_LPI* lpi);
SCIP_Bool SCIPlpiHasPrimalRay(SCIP_LPI* lpi);
SCIP_Bool SCIPlpiHasDualRay(SCIP_LPI* lpi);
SCIP_Bool SCIPlpiIsTimelimExc(SCIP_LPI* lpi);
SCIP_RETCODE SCIPlpiGetSol(SCIP_LPI* lpi, SCIP_Real* objval, SCIP_Real* primsol, SCIP_Real* dualsol,
                           SCIP_Real* activity, SCIP_Real* redcost);
SCIP_RETCODE SCIPlpiGetPrimalRay(SCIP_LPI* lpi, SCIP_Real* ray);
SCIP_RETCODE SCIPlpiGetDualfarkas(SCIP_LPI* lpi, SCIP_Real* dualfarkas);
SCIP_RETCODE SCIPlpiSetIntpar(SCIP_LPI* lpi, SCIP_LPPARAM type, int ival);
SCIP_RETCODE SCIPlpiSetRealpar(SCIP_LPI* lpi, SCIP_LPPARAM type, SCIP_Real dval);
SCIP_Real SCIPlpiInfinity(SCIP_LPI* lpi);
SCIP_RETCODE SCIPlpiGetBase(SCIP_LPI* lpi, int* cstat, int* rstat);
SCIP_RETCODE SCIPlpiSetBase(SCIP_LPI* lpi, const int* cstat, const int* rstat);

#ifdef __cplusplus
}
#endif

#endif // IDOL_HEADER_SCIP_H
