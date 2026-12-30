<div align="center">

# Pragmata VR

**Pragmata in virtual reality, with your own hands.**

![Status](https://img.shields.io/badge/status-work%20in%20progress-orange)
![Release](https://img.shields.io/badge/release-0.4.0-blue)
![Platform](https://img.shields.io/badge/platform-Windows%20PCVR-blue)
![OpenXR](https://img.shields.io/badge/OpenXR-supported-brightgreen)
![Tested](https://img.shields.io/badge/tested%20with-Meta%20Quest-lightgrey)

**[🇺🇸 English](#-english)** · **[🇧🇷 Português](#-português)**

</div>

---

[![Pragmata VR — gameplay video](https://img.youtube.com/vi/LwijN0aSGLc/maxresdefault.jpg)](https://www.youtube.com/watch?v=LwijN0aSGLc)

*Click the image to watch the video on YouTube · Clique na imagem para assistir ao vídeo no YouTube.*

---

## 🇺🇸 English

**Pragmata VR** turns Pragmata on PC into a first‑person VR game. You see through Hugh's eyes, aim and shoot with your controllers, switch weapons with your hand and solve Diana's hacking grid directly with your fingertip.

The story, levels, weapons, enemies and puzzles are still the original Pragmata. What changes is how you play it.

> 🚧 **Work in progress.** Version **0.4.0** is out: download the installer from the [Releases](https://github.com/neto1495mn-sudo/Pragmata-VR/releases/latest) page.

### 🎮 Controls

Described for **Meta Quest Touch** controllers. Controllers work automatically even without a physical gamepad connected to the PC.

| Control | Action |
|---|---|
| **Left stick** | Move (head‑oriented movement) |
| **Right stick** | Turn |
| **Right grip** | Aim / ready the weapon |
| **Right trigger** | Fire |
| **Left trigger** | Secondary action / dodge / thruster |
| **Left grip + Right grip** *(while hacking)* | Touch the hacking panel with your fingertip |
| **Hold R3 + move right hand** | Quick weapon picker (*Half‑Life: Alyx* style) |
| **Short R3 click** | Recenter camera |
| **L3 + R3** | Overdrive |
| **A / B / X / Y** | The original game buttons |
| **Y + B together** | Open and close the mod menu |
| **Left Menu button** | Pause (Start) · with **Left grip**: Select |

### 🔫 Weapons and aiming

- **6DoF aiming.** Your right hand holds and aims the weapon directly in VR, with configurable pitch, weapon weight and recoil — without shaking the camera.
- **Special weapons.** Custom recoil curve for the wave gun, muzzle‑aligned laser beam, straightened LNA cannon and continuous drill haptics.
- **Left‑hand gestures.** OpenXR touch, trigger and grip sensors animate your left hand (fist, point, thumbs‑up, trigger finger).
- **Quick weapon picker.** Hold **R3** to open the weapon cross at your right hand, move your hand (or stick) toward the weapon you want and let go.
- **Haptic feedback.** Vibration on shots, weapon selection and hacking errors.

### 🧩 Hacking with your finger

- **3D hacking panel.** Appears comfortably in view and stays locked in space so it never jitters with your hand.
- **Fingertip touch.** Draw the path cell by cell directly on the grid (and door locks) with your index finger, with a fingertip marker and red highlight + vibration if you skip a cell.
- **See‑through hacking hand.** Your left glove turns translucent during hacking so you can see the grid behind your hand, while your gun hand stays solid.
- **Integrated aim and beam.** The hacking target follows where your weapon points and the blue beam comes out of the panel.

### 🖥️ HUD, menus and cutscenes

- **Customizable 3D HUD.** Adjust distance, size, curvature, head‑locked mode or loose mode that smoothly swings back in front of you as you walk forward. Blur artifacts behind the HUD at lower resolutions are removed.
- **Smart body and Diana handling.** Hugh's head/body are hidden during gameplay and Diana is hidden only while on Hugh's back — she automatically reappears in cutscenes, short scenes and whenever she detaches.
- **Comfortable title, menus and loading.** Auto‑recentered title screen (menus stay fixed in space), level camera in cutscenes/menus, and a **360° black loading screen** around the loading panel to avoid motion sickness.

### ⚡ Performance and native C++ engine

- **Native C++ modules** inside `pragmata_vr.dll` (GUI, hands/weapons, camera/aim, gamepad input, hacking and extras) for lower frame times.
- **Built‑in optimizations:** skips idle fades and background panels, trims distant shadows, dead camera post‑FX and hidden occlusion volumes.
- **Live resolution scaling (`50%`–`100%`)** directly inside the headset menu, with automatic upscaler/black‑screen recovery (DLSS, FSR and Native/Off).

### ⚙️ Mod menu

Press **Y + B together** to open and close it (anchored in space inside the headset). Tabs: **Resolution**, **Vision & comfort**, **HUD & text**, **Weapons**, **Hacking**, plus developer/performance sections.

### 📋 Requirements

- **Pragmata for PC** (`PRAGMATA.exe`, Windows 64‑bit, DirectX 12). The game is **not** included.
- **A PCVR headset with OpenXR.** Tested with **Meta Quest**.

### 📦 Installation

Download **PragmataVR-Setup.exe** from this repository's [**Releases**](https://github.com/neto1495mn-sudo/Pragmata-VR/releases/latest) page and run it.

- Automatically detects Pragmata on Steam (or click **Browse...** to pick the folder with `PRAGMATA.exe`).
- Verifies every file with SHA‑256 and never modifies `PRAGMATA.exe`.
- Includes a clean uninstaller (`PragmataVR-Uninstall.exe`) that restores any pre‑existing files.

**Download it only from here.**

### ⚠️ Notice

Fan project, not affiliated with or endorsed by Capcom. Pragmata is a Capcom trademark. Use at your own risk and **back up your save**.

---

## 🇧🇷 Português

**Pragmata VR** transforma o Pragmata de PC em um jogo de VR em primeira pessoa. Você enxerga pelos olhos do Hugh, mira e atira com os controles, troca de arma com a mão e resolve a grade de hacking da Diana diretamente com a ponta do dedo.

A história, as fases, as armas, os inimigos e os puzzles continuam sendo os do Pragmata original. O que muda é como você joga.

> 🚧 **Projeto em desenvolvimento.** A versão **0.4.0** já saiu: baixe o instalador na página [Releases](https://github.com/neto1495mn-sudo/Pragmata-VR/releases/latest).

### 🎮 Controles

Descrito para os controles **Meta Quest Touch**. Os controles funcionam automaticamente mesmo sem controle físico conectado ao PC.

| Controle | Ação |
|---|---|
| **Analógico esquerdo** | Andar (na direção em que você olha) |
| **Analógico direito** | Girar |
| **Grip direito** | Mirar / preparar a arma |
| **Gatilho direito** | Atirar |
| **Gatilho esquerdo** | Ação secundária / esquiva / propulsor |
| **Grip esquerdo + Grip direito** *(no hack)* | Tocar o painel de hack com a ponta do dedo |
| **Segurar R3 + mover a mão direita** | Seletor rápido de armas (*estilo Half‑Life: Alyx*) |
| **R3 (toque curto)** | Centralizar câmera |
| **L3 + R3** | Overdrive |
| **A / B / X / Y** | Os botões originais do jogo |
| **Y + B juntos** | Abrir e fechar o menu do mod |
| **Botão de menu (esquerdo)** | Pausa (Start) · com **Grip esquerdo**: Select |

### 🔫 Armas e mira

- **Mira livre em 6DoF.** A mão direita segura e mira a arma direto em VR, com ajuste de inclinação, peso e coice — sem sacudir a câmera.
- **Armas especiais.** Curva de coice própria na arma de onda, laser alinhado ao cano, canhão LNA reto e vibração contínua na britadeira.
- **Gestos da mão esquerda.** Sensores de toque, gatilho e grip do OpenXR animam a mão esquerda (punho, apontar, joinha, indicador).
- **Seletor rápido de armas.** Segure **R3** para abrir a cruz de armas na mão direita, mova a mão (ou o analógico) para a arma desejada e solte.
- **Vibração háptica.** Retorno tátil nos tiros, na troca de arma e ao errar no hack.

### 🧩 Hacking com o dedo

- **Painel de hack 3D.** Abre em uma posição confortável e fica parado no espaço para não tremer junto com a mão.
- **Toque com o dedo.** Desenhe o caminho casa por casa na grade (e nos cadeados de porta) com o indicador, com marcador da ponta do dedo e aviso em vermelho + vibração ao pular uma casa.
- **Mão transparente no hack.** A luva esquerda fica translúcida para você enxergar a grade atrás da mão, mantendo a mão da arma sólida.
- **Alvo e feixe integrados.** O alvo do hack acompanha para onde a arma aponta e o feixe azul sai direto do painel.

### 🖥️ HUD, menus e cenas

- **HUD 3D configurável.** Ajuste distância, tamanho, curvatura, modo fixo na visão ou solto (volta suavemente para a frente ao andar). Remove as manchas coloridas de desfoque atrás do HUD em resoluções menores.
- **Corpo e Diana inteligentes.** O corpo/cabeça do Hugh ficam escondidos no gameplay e a Diana só some enquanto está presa nas costas — ela reaparece automaticamente em cutscenes, cenas rápidas e quando desce das costas.
- **Tela inicial, menus e carregamentos confortáveis.** Tela inicial centralizada automaticamente ao abrir (menus fixos no espaço), câmera reta em cenas/menus e **tela de carregamento 360° preta** ao redor do painel de carregamento para evitar enjoo.

### ⚡ Desempenho e motor nativo em C++

- **Módulos críticos em C++ nativo** dentro de `pragmata_vr.dll` (telas/HUD, mãos e armas, câmera e mira, controle, hack e extras) para reduzir o tempo de quadro.
- **Otimizações integradas:** pula fades invisíveis e painéis ociosos, corta sombras distantes, efeitos extras da câmera e volumes ocultos.
- **Escala de resolução ao vivo (`50%`–`100%`)** direto pelo menu no headset, com correção automática de tela preta e rastros ao mudar upscaler (DLSS, FSR ou Desligado).

### ⚙️ Menu do mod

Aperte **Y + B juntos** para abrir e fechar (painel fixo no ambiente). Abas: **Resolução**, **Visão e conforto**, **HUD e textos**, **Armas**, **Hacking** e opções de desempenho/desenvolvimento.

### 📋 Requisitos

- **Pragmata para PC** (`PRAGMATA.exe`, Windows 64 bits, DirectX 12). O jogo **não** vem junto.
- **Headset de PCVR com OpenXR.** Testado com **Meta Quest**.

### 📦 Instalação

Baixe o **PragmataVR-Setup.exe** na página [**Releases**](https://github.com/neto1495mn-sudo/Pragmata-VR/releases/latest) deste repositório e execute.

- Detecta automaticamente o Pragmata na Steam (ou clique em **Procurar...** e escolha a pasta do `PRAGMATA.exe`).
- Confere todos os arquivos por SHA‑256 e nunca modifica o `PRAGMATA.exe`.
- Inclui desinstalador limpo (`PragmataVR-Uninstall.exe`) que restaura qualquer arquivo original.

**Baixe somente daqui.**

### ⚠️ Aviso

Projeto de fã, sem ligação com a Capcom. Pragmata é marca da Capcom. Use por sua conta e risco e **guarde uma cópia do seu save**.

---

<div align="center">

**Pragmata VR** · by **Neto1495**

</div>
