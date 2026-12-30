# Faza 8 - gasenje i curenje memorije

Racunar: DESKTOP-RQO1I1L, AMD Ryzen 5 3500U with Radeon Vega Mobile Gfx, RAM nije ocitan (WMI je vratio Access denied), Windows 10.0.19045. Datum mjerenja: 2026-12-31. Commit prije izmjena: a33c5cd.

## Redosled gasenja mastera
1. Ctrl+C / Ctrl+Break / zatvaranje prozora postavlja g_shutdown.
2. TR izlazi (<= 100 ms).
3. queue.Close() budi TW-ove; TW u poslu izlazi posle najvise jednog timeout-a.
4. TI, TK i TN izlaze.
5. Join svih niti, ukupno najvise 5 s.
6. Zatvaranje soketa i brisanje objekata, konacni brojaci, WSACleanup.

Odstupanje od plana: Connect timeout je 800 ms (u planu 1000 ms), da gasenje stane ispod 1 s.

## Testovi gasenja (Debug)
| Scenario | Ocekivano | Izmereno | Prosao |
|---|---|---|---|
| 1 K=100 | < 3 s, bez curenja | master 156 ms, operater 15 ms, simulator 500 ms | da |
| 2 svi OFFLINE | < 1 s | master 188 ms | da |
| 3 RTU cuti | < 3 s | master 1157 ms, simulator 0 ms | da |
| 4 3 operatera | ne padaju, pokusavaju ponovo | sva 3 ostala ziva i pokusavala ponovo; master 141 ms | da |
| 5 20 x start/stop | kod 0, stabilno | simulator handles 118..118, threads 24..24; master 107..107, 17..17; operater 62..62, 5..5 | da |
| 6 10 min | soak i counter snimanje | `--soak 10` zavrsio sa kodom 0; master 171 ms, operater 16 ms, simulator 500 ms; counter CSV snimljen | da (UMDH čeka mjerenje) |

## UMDH (Release, 10 RTU, 10 min)

Ceka mjerenje kolege. U ovom izvjestaju nema UMDH razlika ni zakljucka o heap stackovima. Lokalni UMDH izlaz nije upotrebljiv za analizu jer unosi imaju `BackTrace0` i stack traceovi nisu prikupljeni.

| Program | Ukupna razlika (B) | Objasnjenje najvecih stavki |
|---|---|---|
| ScadaServer | čeka mjerenje | UMDH stack traceovi nisu dostupni |
| RtuSimulator | čeka mjerenje | UMDH stack traceovi nisu dostupni |
| OperatorClient | čeka mjerenje | UMDH stack traceovi nisu dostupni |

## Performance counter-i

CSV: [faza8_rad.csv](faza8_rad.csv), 10-minutni `--soak 10` run. Prvi/prosjecni/maksimalni/zadnji uzorci:

| Counter | prvi | prosek | maksimum | poslednji |
|---|---:|---:|---:|---:|
| Process(ScadaServer)\% Processor Time | 0.0 | 0.0 | 2.9 | 0.0 |
| Process(ScadaServer)\Private Bytes | 2,924,544 | 2,918,181.5 | 2,957,312 | 2,899,968 |
| Process(ScadaServer)\Handle Count | 112 | 111.4 | 112 | 111 |
| Process(ScadaServer)\Thread Count | 14 | 13.7 | 15 | 13 |
| Process(ScadaServer)\IO Data Bytes/sec | 0.0 | 131.7 | 266.0 | 264.7 |
| Process(RtuSimulator)\% Processor Time | 0.0 | 0.0 | 1.5 | 0.0 |
| Process(RtuSimulator)\Private Bytes | 2,138,112 | 2,150,918.8 | 2,195,456 | 2,138,112 |
| Process(RtuSimulator)\Handle Count | 123 | 123.0 | 123 | 123 |
| Process(RtuSimulator)\Thread Count | 21 | 21.4 | 23 | 21 |
| Process(RtuSimulator)\IO Data Bytes/sec | 116.6 | 61.3 | 123.9 | 0.0 |
| Process(OperatorClient)\% Processor Time | 0.0 | 0.0 | 0.0 | 0.0 |
| Process(OperatorClient)\Private Bytes | 794,624 | 793,088.0 | 831,488 | 770,048 |
| Process(OperatorClient)\Handle Count | 67 | 66.4 | 67 | 66 |
| Process(OperatorClient)\Thread Count | 2 | 1.8 | 3 | 1 |
| Process(OperatorClient)\IO Data Bytes/sec | 0.0 | 24.6 | 50.0 | 0.0 |
| System\Context Switches/sec | 3,502.5 | 6,867.7 | 32,853.8 | 10,897.1 |

Grafici: [CPU](faza8_rad_cpu.png), [Private Bytes](faza8_rad_memorija.png), [Handle Count](faza8_rad_handle.png), [Thread Count](faza8_rad_niti.png).

## Zakljucak

Debug i Release x64 buildovi prosli su bez gresaka i upozorenja. DsTests, ProtoTests i FunctionalTests prosli su; DsTests i ProtoTests prosli su i 100 uzastopnih pokretanja. Scenariji gasenja 1–5 i 10-minutni soak sa performance counter snimanjem prosli su. Counteri su ostali u prikazanim rasponima. UMDH mjerenje jos ceka kolegu; Faza 8 nije oznacena kao zavrsena.
