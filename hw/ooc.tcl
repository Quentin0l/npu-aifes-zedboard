# ooc.tcl : implémente l'IP npu_axi seule (hors contexte), sans le block design,
# et dit si elle tient une période d'horloge donnée. Quelques minutes au lieu des
# dix du système complet : c'est l'outil pour itérer sur le timing.
# Provenance : leçon 8 du parcours « NPU sur ZedBoard » (fourni).
#
# Depuis la racine du dépôt :
#   vivado -mode batch -nojournal -nolog -source hw/ooc.tcl -tclargs 10.0
# Rapports dans hw/build/ooc/ : timing.txt (résumé), chemins.txt (les 6 pires
# chemins, en détail), util.txt (ressources).
set racine [file normalize [file join [file dirname [info script]] ..]]
set periode [expr {[llength $argv] ? [lindex $argv 0] : 10.0}]
set sortie [file join $racine hw build ooc]
file mkdir $sortie
set m [file join $racine rtl moteur]
set a [file join $racine rtl axi]

read_verilog [file join $a npu_axi.v]
read_verilog -sv [list $m/mac.sv $m/mac_row.sv $m/weight_buffer.sv $m/pass_engine.sv \
    $m/requant.sv $m/lut_ram.sv $m/weight_fifo.sv $m/layer_seq.sv $m/layer_engine.sv \
    $a/npu_regs.sv $a/npu_flux.sv]
synth_design -top npu_axi -part xc7z020clg484-1 -mode out_of_context
create_clock -period $periode -name aclk [get_ports axi_aclk]
opt_design
place_design
phys_opt_design
route_design

report_timing_summary -no_header -no_detailed_paths -file $sortie/timing.txt
report_timing -max_paths 6 -nworst 1 -unique_pins -file $sortie/chemins.txt
report_utilization -file $sortie/util.txt
puts "OOC periode $periode ns : WNS [get_property SLACK [get_timing_paths -setup]] ns, WHS [get_property SLACK [get_timing_paths -hold]] ns"
# Le pire chemin vers chaque partie de l'IP
foreach {nom motif} {mac *u_pass/mr/* requant *u_requant/* activations *u_act/* sequenceur *u_seq/* registres *u_regs/* flux *u_flux/*} {
    set c [get_timing_paths -setup -max_paths 1 -to [get_cells -hier -filter "NAME =~ $motif && IS_SEQUENTIAL"]]
    if {[llength $c]} {
        puts [format "  vers %-12s slack %7.3f ns, %2d niveaux, depuis %s" $nom [get_property SLACK $c] \
            [get_property LOGIC_LEVELS $c] [get_property STARTPOINT_PIN $c]]
    }
}
