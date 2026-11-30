`timescale 1ns / 1ps

// =============================================================================
// mac_row.sv : une rangée de nb_mac_g MAC, en dataflow output-stationary.
// Chaque MAC calcule UNE sortie de la couche : y[k] = somme sur j de W[k][j] * x[j].
//
// Spécification. Les tests la vérifient à la lettre.
//   R1. Le MAC k reçoit l'entrée x_i, la même pour tous (elle est diffusée),
//       et l'octet k de w_i : w_i[8k+7 : 8k]. L'octet 0 (bits 7:0) va au MAC 0.
//   R2. L'accumulateur du MAC k sort sur le champ k de acc_o :
//       acc_o[acc_width_g*(k+1)-1 : acc_width_g*k].
//   R3. clock_i, resetb_i, clear_i et valid_i vont à TOUS les MAC.
//   Chaque MAC est une instance de mac.sv.
// =============================================================================

module mac_row #(
    parameter nb_mac_g    = 8,
    parameter acc_width_g = 32
) (
    input  logic                            clock_i,
    input  logic                            resetb_i,
    input  logic                            clear_i,
    input  logic                            valid_i,
    input  logic signed [7:0]               x_i,
    input  logic [nb_mac_g*8-1:0]           w_i,
    output logic [nb_mac_g*acc_width_g-1:0] acc_o
);

    genvar i;
    generate 
        for (i=0; i<nb_mac_g; i++) begin: g_macs
            
            mac mac_i(
                .clock_i(clock_i),
                .resetb_i(resetb_i),
                .clear_i(clear_i),
                .valid_i(valid_i),
                .a_i(x_i),
                .b_i  (w_i[8*i +: 8]),
                .acc_o(acc_o[acc_width_g*i +: acc_width_g])
            );
        end: g_macs
    endgenerate

endmodule : mac_row
