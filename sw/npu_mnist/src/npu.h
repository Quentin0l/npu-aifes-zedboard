/* npu.h : le pilote du NPU v2, vu du Cortex-A9 (bare-metal).
 * Provenance : leçon 7 du parcours « NPU sur ZedBoard » (fourni).
 * La référence est le contrat : docs/interface.md (registres §2, flux §3, exemple §7).
 */
#ifndef NPU_H
#define NPU_H

#include <stdint.h>

/* L'IP n'a pas de pilote Vitis : son adresse vient de l'Address Editor. */
#define NPU_BASEADDR    0x40000000u
#define NPU_VERSION_V2  0x4E505502u

/* Registres (§2) : décalages en octets. */
#define NPU_VERSION     0x00u
#define NPU_SCRATCH     0x04u
#define NPU_CYCLES      0x08u
#define NPU_CTRL        0x0Cu   /* bit 0 : START */
#define NPU_STATUS      0x10u   /* bit 0 : BUSY, bit 1 : DONE */
#define NPU_DUREE       0x14u
#define NPU_FLUX        0x18u
#define NPU_W_ADDR      0x1Cu
#define NPU_BIAS_ADDR   0x20u
#define NPU_BIAS_DATA   0x24u
#define NPU_ACT_ADDR    0x28u
#define NPU_ACT_DATA    0x2Cu
#define NPU_N           0x30u
#define NPU_M           0x34u
#define NPU_W_BASE      0x38u
#define NPU_IN_BASE     0x3Cu
#define NPU_OUT_BASE    0x40u
#define NPU_BIAS_BASE   0x44u
#define NPU_M0          0x48u
#define NPU_SHIFT       0x4Cu
#define NPU_ZP          0x50u
#define NPU_OPTIONS     0x54u

#define NPU_STATUS_BUSY 0x1u
#define NPU_STATUS_DONE 0x2u
#define NPU_FLUX_BOUCLE 0u
#define NPU_FLUX_TAMPON 1u
#define NPU_FLUX_FILE   2u
#define NPU_OPT_RELU     0x1u
#define NPU_OPT_W_STREAM 0x2u

/* Le descripteur d'une couche (§7) ; « mots » sert au DMA d'une couche en flux. */
typedef struct {
    uint32_t n, m, w_base, mots, in_base, out_base, bias_base, m0, shift;
    int32_t  zp;
    uint32_t options;
} npu_couche_t;

/* Vérifie VERSION et prépare le DMA. Rend 0 si tout va bien. */
int  npu_init(void);
/* Charge des mots de poids dans le tampon, à partir de l'adresse 0 (FLUX = TAMPON). */
int  npu_charger_tampon(const uint64_t *mots, uint32_t nb_mots);
/* Charge nb biais à partir de l'adresse 0 (fenêtre BIAS_DATA). */
void npu_charger_biais(const int32_t *biais, uint32_t nb);
/* Écrit n activations à partir de l'adresse base (fenêtre ACT_DATA). */
void npu_ecrire_activations(uint32_t base, const int8_t *x, uint32_t n);
/* Lit n activations à partir de l'adresse base (fenêtre ACT_DATA). */
void npu_lire_activations(uint32_t base, int8_t *y, uint32_t n);
/* Exécute une couche ; flux = ses poids si elle est en flux, NULL sinon.
 * Rend DUREE (cycles), ou 0 en cas d'erreur. */
uint32_t npu_couche(const npu_couche_t *c, const uint64_t *flux);
/* Un pixel MNIST (0 à 255) -> int8, exactement comme AIfES (§6). */
int8_t npu_quantifier(uint8_t pixel);

#endif
