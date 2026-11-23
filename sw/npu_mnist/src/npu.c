/* npu.c : le pilote du NPU v2 (bare-metal, Cortex-A9).
 * Provenance : leçon 7 du parcours « NPU sur ZedBoard » (fourni, avec deux TODO).
 * La référence est le contrat : docs/interface.md (§3.3 et §7).
 */
#include <stddef.h>
#include "npu_reseau.h"
#include "xparameters.h"
#include "xil_io.h"
#include "xil_cache.h"
#include "xaxidma.h"
#include "npu.h"

static XAxiDma dma;

static inline void ecrire(uint32_t reg, uint32_t v) { Xil_Out32(NPU_BASEADDR + reg, v); }
static inline uint32_t lire(uint32_t reg) { return Xil_In32(NPU_BASEADDR + reg); }

int npu_init(void)
{
    if (lire(NPU_VERSION) != NPU_VERSION_V2) return 1;
    XAxiDma_Config *cfg = XAxiDma_LookupConfig(XPAR_XAXIDMA_0_BASEADDR);
    if (cfg == NULL || XAxiDma_CfgInitialize(&dma, cfg) != XST_SUCCESS) return 2;
    if (XAxiDma_HasSg(&dma)) return 3;
    XAxiDma_IntrDisable(&dma, XAXIDMA_IRQ_ALL_MASK, XAXIDMA_DMA_TO_DEVICE);
    XAxiDma_IntrDisable(&dma, XAXIDMA_IRQ_ALL_MASK, XAXIDMA_DEVICE_TO_DMA);
    return 0;
}

/* Lance un transfert MM2S (mémoire -> flux), sans attendre sa fin. Rend 0 si lancé. */
static int dma_envoyer(const uint64_t *mots, uint32_t nb_mots)
{
    uint32_t octets = nb_mots * 8u;
    Xil_DCacheFlushRange((UINTPTR)mots, octets);
    return XAxiDma_SimpleTransfer(&dma, (UINTPTR)mots, octets, XAXIDMA_DMA_TO_DEVICE) == XST_SUCCESS ? 0 : 1;
}

/* Attend la fin du transfert MM2S en cours. */
static void dma_attendre(void)
{
    while (XAxiDma_Busy(&dma, XAXIDMA_DMA_TO_DEVICE)) { }
}

/* TODO A : charger nb_mots mots dans le tampon de poids, à partir de l'adresse 0.
 * Suis le « Démarrage » du §7 : FLUX = TAMPON, W_ADDR = 0, DMA, attente, puis
 * vérifie que W_ADDR vaut nb_mots. Rends 0 si c'est le cas, 1 si le DMA ne part
 * pas, 2 si des mots manquent. */
int npu_charger_tampon(const uint64_t *mots, uint32_t nb_mots)
{
    ecrire(NPU_FLUX, NPU_FLUX_TAMPON);
    ecrire(NPU_W_ADDR, 0);
    if (dma_envoyer(mots, nb_mots) != 0) return 1;
    dma_attendre();
    return lire(NPU_W_ADDR) == nb_mots ? 0 : 2;   /* tous les mots sont arrivés */
}

void npu_charger_biais(const int32_t *biais, uint32_t nb)
{
    ecrire(NPU_BIAS_ADDR, 0);
    for (uint32_t i = 0; i < nb; i++) ecrire(NPU_BIAS_DATA, (uint32_t)biais[i]);
}

void npu_ecrire_activations(uint32_t base, const int8_t *x, uint32_t n)
{
    ecrire(NPU_ACT_ADDR, base);
    for (uint32_t i = 0; i < n; i++) ecrire(NPU_ACT_DATA, (uint32_t)(uint8_t)x[i]);
}

void npu_lire_activations(uint32_t base, int8_t *y, uint32_t n)
{
    ecrire(NPU_ACT_ADDR, base);
    for (uint32_t i = 0; i < n; i++) y[i] = (int8_t)lire(NPU_ACT_DATA);
}

/* TODO B : exécuter la couche décrite par c (§3.3 et « couche 1, en flux » du §7).
 *   1. attendre que le NPU ne soit plus BUSY ;
 *   2. écrire les 10 registres de la couche, de N à OPTIONS ;
 *   3. si la couche est en flux (bit W_STREAM d'OPTIONS) : FLUX = FILE, puis lancer
 *      le DMA de ses c->mots mots (rendre 0 si flux vaut NULL ou si le DMA ne part pas) ;
 *   4. START, puis attendre DONE ;
 *   5. si la couche est en flux, attendre aussi la fin du DMA ;
 *   6. rendre DUREE. */
uint32_t npu_couche(const npu_couche_t *c, const uint64_t *flux)
{
    while (lire(NPU_STATUS) & NPU_STATUS_BUSY) { }
    ecrire(NPU_N, c->n);
    ecrire(NPU_M, c->m);
    ecrire(NPU_W_BASE, c->w_base);
    ecrire(NPU_IN_BASE, c->in_base);
    ecrire(NPU_OUT_BASE, c->out_base);
    ecrire(NPU_BIAS_BASE, c->bias_base);
    ecrire(NPU_M0, c->m0);
    ecrire(NPU_SHIFT, c->shift);
    ecrire(NPU_ZP, (uint32_t)c->zp);
    ecrire(NPU_OPTIONS, c->options);
    if (c->options & NPU_OPT_W_STREAM) {
        ecrire(NPU_FLUX, NPU_FLUX_FILE);
        if (flux == NULL || dma_envoyer(flux, c->mots) != 0) return 0;
    }
    ecrire(NPU_CTRL, 1u);
    while ((lire(NPU_STATUS) & NPU_STATUS_DONE) == 0) { }
    if (c->options & NPU_OPT_W_STREAM) dma_attendre();
    return lire(NPU_DUREE);
}

int8_t npu_quantifier(uint8_t pixel)
{
    /* (256p - 32385) div 510, arrondi vers le bas. Le numérateur est rendu positif
     * (+ 510 x 64) : la division entière du C tronque vers zéro, pas vers le bas. */
    return (int8_t)((256 * (int32_t)pixel + 255) / 510 - 64);
}
