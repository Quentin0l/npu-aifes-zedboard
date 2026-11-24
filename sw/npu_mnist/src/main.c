/* main.c : MNIST sur la ZedBoard, par AIfES sur l'ARM et par le NPU dans la PL.
 * Provenance : leçon 7 du parcours « NPU sur ZedBoard » (fourni).
 *
 * Pour chacune des 256 images de mnist_test_data.h (celles de l'application AIfES
 * du 6 novembre) : AIfES calcule ses 10 logits int8 sur le Cortex-A9, le NPU calcule
 * les siens, et on compare au bit près. On compte aussi les bonnes classifications
 * et on chronomètre les deux.
 *
 * AIfES (licence AGPL-3.0) n'est pas copié dans le dépôt : ses sources et
 * aifes_q7_fnn.h, aifes_q7_weights.h, mnist_test_data.h restent dans
 * ~/Documents/Vitis/app_component/src (voir UserConfig.cmake, leçon 7).
 */
#include <stdio.h>
#include "npu.h"
#include "npu_reseau.h"

/* Hors Arduino, AIfES ne déclare pas aiprint et aiprint_uint. */
int aiprint(const char *s) { return printf("%s", s); }
int aiprint_uint(const char *format, unsigned int v) { return printf(format, v); }

/* Les macros AILAYER_*_A() du fichier généré n'initialisent pas tous les champs. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#include "aifes_q7_fnn.h"
#pragma GCC diagnostic pop
#include "mnist_test_data.h"

/* Après AIfES : xil_types.h ne redéfinit TRUE et FALSE que s'ils n'existent pas. */
#include "xiltimer.h"

#define DETAILS 3          /* images dont on affiche les logits */
#define NPU_PERIODE_NS 30  /* FCLK_CLK0 = 33,333 MHz */

/* AIfES, comme aifes_q7_fnn_inference() ; on garde les int8 de la couche dense 5,
 * avant le softmax (comme tb/reseau/aifes_logits.c, qui a produit aifes_logits.txt). */
static void aifes_logits(const uint8_t *pixels, int8_t logits[NPU_NB_LOGITS])
{
    static float entree_f32[INPUTS];
    static int8_t entree_q7[INPUTS];
    for (uint32_t i = 0; i < INPUTS; i++) entree_f32[i] = pixels[i] / 255.0f - 0.5f;
    aitensor_t in_f32 = AITENSOR_2D_F32(input_layer_shape, entree_f32);
    aimath_q7_params_t in_q = { .shift = 7, .zero_point = 0 };
    aitensor_t in = AITENSOR_2D_Q7(input_layer_shape, &in_q, entree_q7);
    aimath_q7_quantize_tensor_from_f32(&in_f32, &in);
    aimath_q7_params_t out_q;
    int8_t softmax[OUTPUTS];
    aitensor_t out = AITENSOR_2D_Q7(output_layer_shape, &out_q, softmax);
    aialgo_inference_model(&model, &in, &out);
    const int8_t *dense5 = (const int8_t *)dense_layer_5.base.result.data;
    for (int i = 0; i < NPU_NB_LOGITS; i++) logits[i] = dense5[i];
}

/* Le NPU : l'image, les 5 couches, les logits. Rend la somme des DUREE (cycles). */
static uint32_t npu_logits(const uint8_t *pixels, int8_t logits[NPU_NB_LOGITS])
{
    static int8_t entree[NPU_ENTREES];
    for (uint32_t i = 0; i < NPU_ENTREES; i++) entree[i] = npu_quantifier(pixels[i]);
    npu_ecrire_activations(NPU_ZONE_ENTREE, entree, NPU_ENTREES);
    uint32_t cycles = 0;
    for (uint32_t l = 0; l < NPU_NB_COUCHES; l++) {
        const npu_couche_t *c = &npu_couches[l];
        uint32_t d = npu_couche(c, (c->options & NPU_OPT_W_STREAM) ? npu_poids_flux : NULL);
        if (d == 0) return 0;
        cycles += d;
    }
    npu_lire_activations(NPU_ZONE_LOGITS, logits, NPU_NB_LOGITS);
    return cycles;
}

static int argmax(const int8_t *v, int n)
{
    int k = 0;
    for (int i = 1; i < n; i++) if (v[i] > v[k]) k = i;
    return k;
}

static void afficher(const char *qui, const int8_t *v)
{
    printf("  %-6s", qui);
    for (int i = 0; i < NPU_NB_LOGITS; i++) printf(" %4d", v[i]);
    printf("\r\n");
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("\r\n=== MNIST : AIfES sur l'ARM contre le NPU dans la PL ===\r\n");

    int e = npu_init();
    if (e != 0) { printf("npu_init : erreur %d (1 = VERSION, 2-3 = DMA)\r\n", e); return 1; }
    if (npu_charger_tampon(npu_poids_tampon, sizeof npu_poids_tampon / 8) != 0) {
        printf("chargement du tampon de poids : W_ADDR ne vaut pas %u\r\n",
               (unsigned)(sizeof npu_poids_tampon / 8));
        return 1;
    }
    npu_charger_biais(npu_biais, sizeof npu_biais / 4);
    printf("NPU pret : %u mots dans le tampon, %u biais\r\n",
           (unsigned)(sizeof npu_poids_tampon / 8), (unsigned)(sizeof npu_biais / 4));
    if (aifes_q7_fnn_create_model() == 1) { printf("AIfES : echec du modele\r\n"); return 1; }

    const XTime cps = COUNTS_PER_SECOND;
    XTime t_aifes = 0, t_npu = 0, t0, t1;
    uint64_t cycles_npu = 0;
    int identiques = 0, justes_aifes = 0, justes_npu = 0;
    int8_t la[NPU_NB_LOGITS], ln[NPU_NB_LOGITS];

    for (int n = 0; n < MNIST_TEST_COUNT; n++) {
        XTime_GetTime(&t0);
        aifes_logits(mnist_test_images[n], la);
        XTime_GetTime(&t1);
        t_aifes += t1 - t0;

        XTime_GetTime(&t0);
        uint32_t c = npu_logits(mnist_test_images[n], ln);
        XTime_GetTime(&t1);
        t_npu += t1 - t0;
        if (c == 0) { printf("image %d : erreur du NPU\r\n", n); return 1; }
        cycles_npu += c;

        int pareil = 1;
        for (int i = 0; i < NPU_NB_LOGITS; i++) pareil &= (la[i] == ln[i]);
        identiques += pareil;
        justes_aifes += (argmax(la, NPU_NB_LOGITS) == mnist_test_labels[n]);
        justes_npu += (argmax(ln, NPU_NB_LOGITS) == mnist_test_labels[n]);

        if (n < DETAILS || !pareil) {
            printf("\r\nImage %d (etiquette %d) %s\r\n", n, mnist_test_labels[n],
                   pareil ? ": logits identiques" : ": LOGITS DIFFERENTS");
            afficher("AIfES", la);
            afficher("NPU", ln);
        }
    }

    unsigned us_aifes = (unsigned)(t_aifes * 1000000ull / cps / MNIST_TEST_COUNT);
    unsigned us_npu = (unsigned)(t_npu * 1000000ull / cps / MNIST_TEST_COUNT);
    printf("\r\n--- %d images ---\r\n", MNIST_TEST_COUNT);
    printf("Logits identiques au bit pres : %d / %d\r\n", identiques, MNIST_TEST_COUNT);
    printf("Bonnes reponses : AIfES %d, NPU %d\r\n", justes_aifes, justes_npu);
    unsigned cycles = (unsigned)(cycles_npu / MNIST_TEST_COUNT);
    printf("Temps moyen par image : AIfES %u us, NPU %u us\r\n", us_aifes, us_npu);
    printf("  dont calcul du NPU (somme des DUREE) : %u cycles, %u us\r\n",
           cycles, cycles * NPU_PERIODE_NS / 1000u);
    /* En dixièmes, arrondis : x1,5 plutôt que x1. */
    unsigned us_calcul = cycles * NPU_PERIODE_NS / 1000u;
    unsigned acc = us_npu ? (20u * us_aifes / us_npu + 1u) / 2u : 0;
    unsigned acc_calcul = us_calcul ? (20u * us_aifes / us_calcul + 1u) / 2u : 0;
    printf("Acceleration : x%u.%u (calcul seul : x%u.%u)\r\n",
           acc / 10u, acc % 10u, acc_calcul / 10u, acc_calcul % 10u);
    return 0;
}
