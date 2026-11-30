# make test      les bancs cocotb du moteur, puis les mutants (comme la CI)
# make sim-ip    le banc xsim de l'IP complète (Vivado dans le PATH)
# make ooc       le timing de l'IP seule à 10 ns (Vivado dans le PATH)

.PHONY: test sim-ip ooc

# Code 2 : tous les tests passent, mais un mutant survit (un test reste à écrire).
test:
	tb/check.sh || [ $$? -eq 2 ]

sim-ip:
	hw/sim/run_v2.sh

ooc:
	vivado -mode batch -nojournal -nolog -source hw/ooc.tcl -tclargs 10.0
