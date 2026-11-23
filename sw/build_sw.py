# build_sw.py : reconstruit la plateforme et les applications depuis git, dans un
# workspace jetable (build/sw_ci), pour vérifier que tout compile.
# Lancer depuis la racine du dépôt :  vitis -s sw/build_sw.py
import os
import shutil
import subprocess
import vitis

sw = os.path.dirname(os.path.abspath(__file__))
racine = os.path.normpath(os.path.join(sw, ".."))
ws = os.path.join(racine, "build", "sw_ci")   # hors de sw/ : Vitis ne le voit pas
xsa = os.path.join(racine, "hw", "build", "system.xsa")
shutil.rmtree(ws, ignore_errors=True)

# 0. Les fichiers générés, qui ne sont pas dans git : le réseau rangé pour le NPU.
subprocess.run(["python3", os.path.join(racine, "tb", "reseau", "exporter_c.py")], check=True)

client = vitis.create_client()
client.set_workspace(ws)

# 1. La plateforme : le XSA, un domaine standalone sur le premier Cortex-A9.
plateforme = client.create_platform_component(
    name="zed_npu", hw_design=xsa, os="standalone",
    cpu="ps7_cortexa9_0", domain_name="standalone_ps7_cortexa9_0")
plateforme.build()

# 2. Les applications : chacune vide, plus les .c et .h de son src/ et, si elle en
#    a un dans git, son UserConfig.cmake (npu_mnist : AIfES, -O2).
APPLICATIONS = ("npu_hello", "npu_dma", "npu_mnist")
for nom in APPLICATIONS:
    src = os.path.join(sw, nom, "src")
    app = client.create_app_component(
        name=nom, platform=client.find_platform_in_repos("zed_npu"),
        domain="standalone_ps7_cortexa9_0", template="empty_application")
    sources = sorted(f for f in os.listdir(src) if f.endswith((".c", ".h")))
    app.import_files(from_loc=src, files=sources, dest_dir_in_cmp="src")
    config = os.path.join(src, "UserConfig.cmake")
    if os.path.exists(config):
        shutil.copy(config, os.path.join(ws, nom, "src", "UserConfig.cmake"))
    app.build()

vitis.dispose()
