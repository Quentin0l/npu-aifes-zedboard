// Mutant : une copie de rtl/moteur/mac.sv avec un bug planté. Les bancs cocotb
// doivent le détecter (tb/verifier.py).
`timescale 1ns / 1ps


module mac #(
    parameter acc_width_g = 32
) (
    input  logic                          clock_i,
    input  logic                          resetb_i,
    input  logic                          clear_i,
    input  logic                          valid_i,
    input  logic signed [7:0]             a_i,
    input  logic signed [7:0]             b_i,
    output logic signed [acc_width_g-1:0] acc_o
);

    logic        [15:0]            product_s;   // produit sur 16 bits
    logic signed [acc_width_g-1:0] acc_s;

    assign product_s = a_i * b_i;

    always_ff @(posedge clock_i or negedge resetb_i) begin : seq_0
        if (resetb_i == 1'b0)
            acc_s <= '0;
        else if (clear_i == 1'b1)
            acc_s <= '0;
        else if (valid_i == 1'b1)
            acc_s <= acc_s + acc_width_g'(product_s);
    end : seq_0

    assign acc_o = acc_s;

endmodule : mac
