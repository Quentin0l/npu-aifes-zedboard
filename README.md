# Accélération matérielle de l'inférence d'un réseau AIfES sur ZedBoard

Un accélérateur int8 (NPU) écrit en SystemVerilog, intégré dans la logique programmable d'un Zynq-7020 (ZedBoard). Il exécute un réseau de neurones MNIST quantifié par [AIfES](https://github.com/Fraunhofer-IMS/AIfES_for_Arduino), et rend **exactement les mêmes sorties qu'AIfES** sur le Cortex-A9, plus vite.

[![CI](https://github.com/Quentin0l/npu-aifes-zedboard/actions/workflows/ci.yml/badge.svg)](https://github.com/Quentin0l/npu-aifes-zedboard/actions/workflows/ci.yml)

## Résultats

Le réseau : un MLP 784 → 512 → 256 → 128 → 64 → 10 (ReLU), entraîné sous Keras sur MNIST puis quantifié en Q7 (int8) par AIfES-Converter. Sa précision quantifiée est de 97,85 % sur les 10 000 images de test.

Mesures sur la carte, moyenne sur 256 images de test, AIfES compilé en `-O2` :

| | Par image | Accélération |
|---|---|---|
| AIfES sur le Cortex-A9 (667 MHz) | 5 058 µs | référence |
| NPU vu de l'ARM (préparation + calcul) | 1 549 µs | **× 3,3** |
| Calcul du NPU seul (73 075 cycles à 100 MHz) | 731 µs | × 6,9 |

- **256 images sur 256 ont des logits identiques au bit près** à ceux d'AIfES, et 252 bonnes réponses de part et d'autre.
- **Le timing est respecté à 100 MHz** dans le système complet : WNS = +0,45 ns, WHS = +0,02 ns. L'accélérateur occupe 10 % des LUT, 67 des 140 BRAM et 12 DSP48E1.

## Architecture

```mermaid
flowchart LR
    subgraph PS["PS : Cortex-A9, 667 MHz"]
        arm["Pilote bare-metal<br/>sw/npu_mnist"]
        ddr["DDR3<br/>poids, images"]
    end
    subgraph PL["PL : FCLK_CLK0 = 100 MHz"]
        smc["SmartConnect"]
        dma["AXI DMA<br/>(MM2S)"]
        subgraph NPU["IP npu_axi"]
            regs["npu_regs<br/>registres, descripteur"]
            flux["npu_flux<br/>aiguillage du flux"]
            moteur["layer_engine<br/>8 MAC, requantification"]
        end
    end
    arm -- "AXI4-Lite (GP0)" --> smc --> regs
    ddr -- "AXI4 (HP0)" --> dma -- "AXI4-Stream, 64 bits" --> flux
    regs --> moteur
    flux --> moteur
```

- **Le moteur** (`rtl/moteur/`) calcule une couche dense entière : 8 MAC int8 × int8 → int32 (dans des DSP48E1), qui traitent 8 sorties par passe sur toutes les entrées, puis vident leurs accumulateurs vers la requantification. Il contient un tampon de poids (32 768 mots de 64 bits, en BRAM), un tampon d'activations (2 zones de 1 Ko qui alternent d'une couche à l'autre), 1 024 biais int32, et une file pour les poids qui arrivent en flux. Un séquenceur enchaîne les passes : CLEAR, STREAM, WAIT, DRAIN, FLUSH.
- **L'enveloppe AXI** (`rtl/axi/`) expose 22 registres en AXI4-Lite et reçoit les poids par un flux AXI4-Stream, envoyé par un AXI DMA depuis la DDR.
- **La mémoire impose un découpage.** Les 574 080 poids du réseau dépassent les 573 440 octets de BRAM du XC7Z020. Les poids des couches 2 à 5 (173 Ko) sont donc chargés une seule fois dans le tampon. Ceux de la couche 1 (401 Ko) repassent par le DMA à chaque image, pendant le calcul de cette couche.
- **Le contrat d'interface**, [`docs/interface.md`](docs/interface.md), décrit tout ce qu'il faut pour piloter le NPU : registres, modes du flux, format des poids, rangement en mémoire, et la séquence complète du réseau MNIST.

## Reproduire AIfES au bit près

Les sorties du NPU sont celles d'AIfES à l'octet près, et non approchées. Pour y arriver :

- **Les échelles d'AIfES sont des puissances de deux** (2^−k). Chaque couche est requantifiée avec m0 = 2^30 et SHIFT = k − 1.
- **Le décalage tronque vers −∞, sans arrondi**, comme AIfES. Avec un arrondi, la précision gagnait 0,2 point, mais aucune image ne donnait plus les mêmes logits.
- **Le point zéro de l'entrée est replié hors ligne dans le biais** : b′ = b − z_entrée · Σ W. Le NPU ne manipule que des poids symétriques.
- **Le pixel est quantifié comme AIfES** : (256 p + 255) / 510 − 64, en entiers.
- **La vérification se fait à chaque niveau** : un modèle Python d'AIfES (`tb/aifes_q7.py`), le réseau entier en simulation (`tb/test_reseau.py`), puis la carte, où chaque image est calculée par AIfES et par le NPU, et comparée.

## Atteindre 100 MHz

À 100 MHz, chaque chemin entre deux registres doit tenir en 10 ns. Le vidage d'une sortie (biais, produit 33 × 32 bits, décalage, saturation) en prenait 26,4 en un seul cycle : la première version tournait donc à 33 MHz.

- **La requantification est découpée en 6 étages** (`rtl/moteur/requant.sv`). Le séquenceur retarde l'écriture d'autant (une ligne à retard), puis attend la dernière sortie (état FLUSH). Le débit reste d'une sortie par cycle ; une couche dure 6 cycles de plus.
- **Les MAC passent dans les DSP48E1**, avec un accumulateur à reset synchrone, ce qui permet de le loger dans le registre P du DSP.
- **Un second port de lecture du tampon d'activations** sert l'ARM, et un registre d'entrée est placé devant la requantification.

| Version | WNS à 10 ns |
|---|---|
| Vidage en un cycle (33 MHz) | −16,79 ns (moteur seul) |
| Requantification pipelinée | −0,76 ns |
| + MAC dans les DSP | +0,10 ns |
| + reset synchrone, registre d'entrée, second port | +0,89 ns (IP seule) |
| Système complet | **+0,45 ns** |

Passer de 33 à 100 MHz a fait gagner un facteur 2,1 vu de l'ARM (3 271 → 1 549 µs), et 3 sur le calcul. Il reste environ 690 µs par image côté ARM, indépendantes de la fréquence de la PL : le vidage du cache sur les poids de la couche 1, la quantification, et la partie PS des quelque 870 accès registres. C'est la prochaine marge à gagner.

## Vérification

- **Bancs cocotb** (`tb/`, Verilator) : un banc par brique (MAC, rangée, moteur de passe, requantification, couche), plus le réseau entier contre les logits d'AIfES. Chaque banc est aussi lancé sur des **mutants** (`tb/mutants/`), des copies du RTL avec un bug planté : un banc qui laisse survivre un mutant est incomplet. La CI GitHub lance le tout à chaque push.
- **Banc xsim de l'IP complète** (`hw/sim/run_v2.sh`) : il joue le rôle de l'ARM et du DMA à travers les interfaces AXI, et compare deux couches à une référence.
- **Sur la carte** : `npu_hello` (registres, fréquence de la PL), `npu_dma` (débit du DMA : 793 Mo/s, 99 % du maximum théorique), `npu_mnist` (les 256 images contre AIfES).

## Organisation du dépôt

| Dossier | Contenu |
|---|---|
| `rtl/axi/` | l'enveloppe AXI : `npu_axi.v` (module de tête), `npu_regs.sv`, `npu_flux.sv` |
| `rtl/moteur/` | le moteur : `mac`, `mac_row`, `pass_engine`, `requant`, `layer_seq`, `layer_engine`, tampons |
| `rtl/component.xml` | l'IP empaquetée pour le catalogue Vivado |
| `hw/` | scripts Vivado : `package_ip.tcl`, `bd/system.tcl` (block design), `build_hw.tcl` (bitstream + XSA), `ooc.tcl` (timing de l'IP seule), bancs xsim |
| `sw/` | applications bare-metal : `npu_hello`, `npu_dma`, `npu_mnist` (pilote `npu.c`) ; `build_sw.py` les reconstruit |
| `tb/` | bancs cocotb, modèles de référence Python, mutants ; `tb/reseau/` : paramètres du réseau et données de test |
| `docs/interface.md` | le contrat d'interface du NPU |

## Reconstruire

Outils : Vivado et Vitis 2026.1, les fichiers de carte ZedBoard, Python 3 avec cocotb 2.1 (`requirements.txt`) et Verilator 5.036 ou plus récent.

```bash
tb/check.sh                                               # bancs cocotb et mutants
hw/sim/run_v2.sh                                          # banc xsim de l'IP
vivado -mode batch -source hw/package_ip.tcl              # empaqueter l'IP
mkdir -p hw/build && cd hw/build && vivado -mode batch -source ../build_hw.tcl && cd ../..   # bitstream + hw/build/system.xsa
python3 tb/reseau/exporter_c.py                           # le réseau rangé pour le NPU (npu_reseau.h)
vitis -s sw/build_sw.py                                   # plateforme et applications
```

Pour lancer sur la carte : créer dans Vitis une plateforme depuis `hw/build/system.xsa` et une application vide par dossier de `sw/`, puis *Run*. Les résultats arrivent sur l'UART, à 115 200 bauds :

```bash
stty -F /dev/ttyACM0 115200 raw -echo && cat /dev/ttyACM0
```

**AIfES n'est pas inclus**, à cause de sa licence (AGPL-3.0). `npu_mnist` compile les sources d'AIfES et lit les en-têtes générés par AIfES-Converter (`aifes_q7_fnn.h`, `aifes_q7_weights.h`) et les images (`mnist_test_data.h`) depuis une application AIfES séparée. Son chemin se règle dans `sw/npu_mnist/src/UserConfig.cmake` (`AIFES_APP`).

## Réalisation

Ce projet a été mené en suivant un parcours d'apprentissage guidé par une IA (Claude, d'Anthropic).

- **J'ai écrit** les briques du moteur (MAC, rangée de MAC, moteur de passe, requantification, transitions et compteurs du séquenceur) à partir de spécifications, une partie de leurs bancs cocotb, et l'aiguillage du flux. J'ai fait l'intégration Vivado et Vitis (empaquetage de l'IP, block design, plateforme, applications), d'abord dans les interfaces graphiques. J'ai entraîné et quantifié le réseau avec AIfES, et fait tous les essais et toutes les mesures sur la carte.
- **L'IA a fourni** les spécifications et les squelettes des exercices, l'enveloppe AXI et le câblage du moteur, le pilote et le programme de comparaison avec AIfES, les modèles de référence Python, le vérificateur et les mutants, les scripts de reconstruction et le contrat d'interface. Elle a aussi écrit, à ma demande, la logique de commande des registres et les modifications du passage à 100 MHz. J'ai intégré l'ensemble, je l'ai testé en simulation et validé sur la carte.

## Données et licences

- Les images de test dans `tb/reseau/` viennent de [MNIST](http://yann.lecun.com/exdb/mnist/) (Y. LeCun et C. Cortes), sous licence CC BY-SA 3.0.
- [AIfES for Arduino](https://github.com/Fraunhofer-IMS/AIfES_for_Arduino) (Fraunhofer IMS) est sous AGPL-3.0, et n'est pas redistribué ici.
