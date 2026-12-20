NAME robust-feasibility
ROWS
 N OBJ
 G demand
COLUMNS
 MARKER 'MARKER' 'INTORG'
 x OBJ 0.6
 x demand 1
 MARKER 'MARKER' 'INTEND'
 y OBJ 0
 y demand 1
RHS
 RHS demand 0
BOUNDS
 BV BND x
 LO BND y 0
 UP BND y 1
ENDATA
