// Mutant fourni par le parcours : une copie de rtl/moteur/requant.sv (version 100 MHz,
// leçon 8) avec UN bug planté. Ne l'ouvre pas avant d'avoir écrit tes tests :
// c'est à eux de le trouver.
`timescale 1ns / 1ps
// Provenance : exercice 0005 du parcours (spécification fournie, TODO écrit par l'auteur du dépôt).
// Modifié le 2026-11-13 : plus d'arrondi en Q3, pour donner au bit près les mêmes
// int8 qu'AIfES (aimath_q7_default_linear32_bt), la référence du réseau réel.
// Modifié le 2026-11-23 (leçon 8, 100 MHz) : pipeliné en 6 étages (P1 à P4).

// =============================================================================
// requant.sv : l'unité de requantification. Elle ramène la somme 32 bits d'un
// MAC à un int8, prêt pour la couche suivante.
//
// Spécification. Les tests la vérifient à la lettre.
// Toute l'arithmétique interne est SIGNÉE, sur assez de bits pour être exacte.
//   Q1. v = acc_i + bias_i                 (bias_i : le biais corrigé, en int32)
//   Q2. p = v * m0_i                        (m0_i : le multiplicateur entier, dans [2^30, 2^31))
//   Q3. s = 31 + shift_i ;  r = p >>> s
//       Décalage ARITHMÉTIQUE, sans arrondi : r est tronqué vers -inf, comme
//       dans AIfES. Avec m0_i = 2^30, l'échelle vaut 2^-(shift_i + 1).
//   Q4. y = r + zp_i                        (zp_i : le point zéro de la sortie)
//   Q5. Saturation : q_o = y écrêté dans [plancher, 127], où
//       plancher = zp_i si relu_i = 1 (ReLU), et -128 sinon.
//   Domaine d'emploi : |acc_i + bias_i| < 2^31, et shift_i ≤ 31.
//
// Pipeline (depuis la leçon 8) : le chemin Q1 -> Q5 d'un seul tenant faisait
// 26,4 ns ; à 100 MHz, il faut moins de 10 ns entre deux registres.
//   P1. Un registre sur les entrées acc_i et bias_i, puis un après chaque étape :
//       v (Q1), p en deux registres (Q2), r (Q3), q_o (Q4 et Q5). q_o sort
//       LATENCE = 6 fronts après les entrées.
//   P2. Une entrée par cycle : chaque sortie arrive 6 cycles après son entrée,
//       dans l'ordre.
//   P3. m0_i, shift_i, zp_i, relu_i ne sont pas retardés : ils viennent du
//       descripteur, stable pendant toute la couche.
//   P4. Pas de reset sur ces registres de données : un reset asynchrone
//       empêcherait Vivado de ranger le produit et ses registres dans les DSP.
// =============================================================================

module requant (
    input  logic               clock_i,
    input  logic signed [31:0] acc_i,
    input  logic signed [31:0] bias_i,
    input  logic signed [31:0] m0_i,
    input  logic        [4:0]  shift_i,
    input  logic signed [7:0]  zp_i,
    input  logic               relu_i,
    output logic signed [7:0]  q_o
);

    logic signed [31:0] acc_r_s, bias_r_s;  // les entrées, enregistrées
    logic signed [32:0] v_s;         // Q1 : deux int32 -> 33 bits
    logic signed [64:0] p1_s, p2_s;  // Q2 : 33 x 32 bits
    logic signed [33:0] r_s;         // Q3 : |p| < 2^64, s >= 31 -> 34 bits
    logic signed [34:0] y_s;         // Q4
    logic signed [34:0] plancher_s;  // Q5

    // Étage 0 : les entrées. acc_i sort d'un mux 8:1, bias_i d'une LUT-RAM.
    always_ff @(posedge clock_i) begin : seq_e
        acc_r_s  <= acc_i;
        bias_r_s <= bias_i;
    end : seq_e

    // Étage 1 : Q1.
    always_ff @(posedge clock_i) begin : seq_q1
        v_s <= 33'(acc_r_s) + 33'(bias_r_s);
    end : seq_q1

    // Étages 2 et 3 : Q2. Deux registres, que Vivado range dans les DSP (P4).
    always_ff @(posedge clock_i) begin : seq_q2
        p1_s <= v_s * m0_i;
        p2_s <= p1_s;
    end : seq_q2

    // Étage 4 : Q3.
    always_ff @(posedge clock_i) begin : seq_q3
        r_s <= 34'(p2_s >> (31 + shift_i));
    end : seq_q3

    // Étage 5 : Q4 et Q5, puis le registre de sortie.
    always_comb begin : comb_q4
        y_s        = 35'(r_s) + 35'(zp_i);
        plancher_s = (relu_i == 1'b1) ? 35'(zp_i) : -35'sd128;
    end : comb_q4

    always_ff @(posedge clock_i) begin : seq_q5
        q_o <= (y_s > 35'sd127) ? 8'sd127 : (y_s < plancher_s) ? plancher_s[7:0] : y_s[7:0];
    end : seq_q5

endmodule : requant
