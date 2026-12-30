#pragma once

// Testovi gasenja i merenje curenja (plan, Faza 8).
//   --shutdown          scenariji 1-4 iz 8.3 (master), plus gasenje simulatora i operatera
//   --start-stop [N]    scenario 5: N puta pokreni i ugasi sva tri programa (podrazumevano 20)
//   --soak [min] [--umdh]  scenario 6: duzi rad, typeperf CSV i po zelji UMDH snimci
// Vraca 0 ako je sve proslo, 1 ako neki test padne, 2 za pogresne argumente.
int RunShutdownMode(int argc, char** argv);