"""exporter_c.py : le réseau réel, rangé pour le NPU, en en-tête C pour le Cortex-A9.

Provenance : leçon 7 du parcours « NPU sur ZedBoard » (fourni).

Usage : python3 tb/reseau/exporter_c.py [SORTIE]
        (par défaut : sw/npu_mnist/src/npu_reseau.h)

Lit la mémoire de paramètres d'AIfES (mnist_q7_params.bin), puis écrit, selon le
contrat (docs/interface.md, §3.2 et §7) :
  - npu_poids_flux    : les mots de la couche 1, qui passeront en flux (FLUX = 2) ;
  - npu_poids_tampon  : les mots des couches 2 à 5, l'une après l'autre (FLUX = 1) ;
  - npu_biais         : les biais corrigés b' des 5 couches, à la suite ;
  - npu_couches       : le descripteur de chaque couche.
Le placement est celui de tb/test_reseau.py : couche 1 en flux, zones d'activations
qui alternent (A = 0x000, B = 0x400). Les mots viennent de couche_en_mots
(tb/modele_npu.py) et les descripteurs de descripteurs_npu (tb/aifes_q7.py), les
mêmes fonctions que celles du banc qui reproduit AIfES au bit près.
"""

import math
import sys
from pathlib import Path

ICI = Path(__file__).resolve().parent
RACINE = ICI.parent.parent
sys.path.insert(0, str(ICI.parent))
from aifes_q7 import decoder, descripteurs_npu  # noqa: E402
from modele_npu import couche_en_mots  # noqa: E402

P = 8                         # MAC du NPU
ZONE_A, ZONE_B = 0x000, 0x400
RELU, W_STREAM = 0x1, 0x2     # bits du registre OPTIONS


def tableau_u64(nom, mots):
    lignes = [f"static const uint64_t {nom}[{len(mots)}] __attribute__((aligned(32))) = {{"]
    for i in range(0, len(mots), 4):
        lignes.append("    " + " ".join(f"0x{m:016x}ULL," for m in mots[i:i + 4]))
    lignes.append("};")
    return "\n".join(lignes)


def tableau_s32(nom, valeurs):
    lignes = [f"static const int32_t {nom}[{len(valeurs)}] = {{"]
    for i in range(0, len(valeurs), 8):
        lignes.append("    " + " ".join(f"{v}," for v in valeurs[i:i + 8]))
    lignes.append("};")
    return "\n".join(lignes)


def main():
    sortie = Path(sys.argv[1]) if len(sys.argv) > 1 else RACINE / "sw" / "npu_mnist" / "src" / "npu_reseau.h"
    couches = decoder((ICI / "mnist_q7_params.bin").read_bytes())
    desc = descripteurs_npu(couches)

    flux, tampon, biais, lignes_desc = [], [], [], []
    w_base, bias_base = 0, 0
    for l, (c, d) in enumerate(zip(couches, desc)):
        n, m = len(c.W[0]), len(c.W)
        mots = couche_en_mots(c.W, P)
        assert len(mots) == math.ceil(m / P) * n
        en_flux = (l == 0)
        zone_in, zone_out = (ZONE_A, ZONE_B) if l % 2 == 0 else (ZONE_B, ZONE_A)
        options = (RELU if d["relu"] else 0) | (W_STREAM if en_flux else 0)
        if en_flux:
            flux += mots
            base = 0
        else:
            base = w_base
            tampon += mots
            w_base += len(mots)
        lignes_desc.append(
            f"    {{ {n:4d}, {m:4d}, {base:5d}, {len(mots):5d}, 0x{zone_in:03x}, 0x{zone_out:03x}, "
            f"{bias_base:4d}, 0x{d['m0']:08x}u, {d['shift']:2d}, {d['zp']:4d}, 0x{options:x} }},"
            f"   /* couche {l + 1} : {n} -> {m}{', en flux' if en_flux else ''} */")
        biais += d["b"]
        bias_base += m

    assert all(-2**31 <= b < 2**31 for b in biais)
    texte = f"""/* npu_reseau.h : le réseau MNIST d'AIfES, rangé pour le NPU (docs/interface.md, §3.2 et §7).
 * Généré par tb/reseau/exporter_c.py : ne pas modifier à la main.
 * {len(flux)} mots en flux (couche 1), {len(tampon)} mots pour le tampon (couches 2 à 5),
 * {len(biais)} biais corrigés, {len(couches)} couches.
 */
#ifndef NPU_RESEAU_H
#define NPU_RESEAU_H

#include <stdint.h>
#include "npu.h"

#define NPU_NB_COUCHES   {len(couches)}
#define NPU_ENTREES      {len(couches[0].W[0])}
#define NPU_NB_LOGITS    {len(couches[-1].W)}
#define NPU_ZONE_ENTREE  0x{ZONE_A:03x}
#define NPU_ZONE_LOGITS  0x{(ZONE_B if (len(couches) - 1) % 2 == 0 else ZONE_A):03x}

/*   n     m     w_base  mots   in     out    biais  m0           shift zp  options */
static const npu_couche_t npu_couches[NPU_NB_COUCHES] = {{
{chr(10).join(lignes_desc)}
}};

{tableau_s32("npu_biais", biais)}

{tableau_u64("npu_poids_tampon", tampon)}

{tableau_u64("npu_poids_flux", flux)}

#endif
"""
    sortie.parent.mkdir(parents=True, exist_ok=True)
    sortie.write_text(texte, encoding="utf-8")
    print(f"{sortie} : {len(flux)} mots en flux, {len(tampon)} mots pour le tampon, {len(biais)} biais")


if __name__ == "__main__":
    main()
