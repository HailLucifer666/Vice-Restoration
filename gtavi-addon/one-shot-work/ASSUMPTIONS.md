# ASSUMPTIONS

1. The plan's six "new probes" are the six verification bullets; no extra probe
   is added for the money split, to stay inside the ask.
2. "Remove the weapon badge guard" is implemented as deleting the two Arsenal
   `SetBadge(..., KEROSENE_BADGE_NA)` calls; "make the badge unconditional" is
   implemented on the vehicle guard. Each must fail a different test.
3. `StockStatus` gains `PersistenceFailed = 5` because a boolean cannot express
   the plan's required split at stocks.cpp:91.
4. A corrupt wallet (bad schema, no corrupt `.bak`) stays installed but refuses;
   the plan explicitly leaves recovery from double corruption out of scope.
5. The production `ports` count after wiring is 6/8: player, vehicle, world,
   notify from the game layer plus economy and persistence from `Wiring`.
   Weapon and blip remain unwired and are already pinned by existing tests.
6. The uncommitted wallet UI rows are intended; the page contract test is
   updated to include them rather than removing the rows.
