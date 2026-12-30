<div align="center">

# Pragmata VR

**Pragmata em realidade virtual em primeira pessoa, com mira nas mãos e hacking no toque do dedo.**  
*Pragmata in first-person virtual reality, with motion-controlled aiming and fingertip hacking.*

![Release](https://img.shields.io/badge/release-0.4.0-blue)
![Platform](https://img.shields.io/badge/platform-Windows%20PCVR-blue)
![OpenXR](https://img.shields.io/badge/OpenXR-supported-brightgreen)
![DirectX 12](https://img.shields.io/badge/DirectX%2012-RE%20Engine-informational)
![Tested](https://img.shields.io/badge/tested%20with-Meta%20Quest-lightgrey)

**[🇧🇷 Português](#-português)** · **[🇺🇸 English](#-english)**

</div>

---

[![Pragmata VR — gameplay video](https://img.youtube.com/vi/LwijN0aSGLc/maxresdefault.jpg)](https://www.youtube.com/watch?v=LwijN0aSGLc)

*Clique na imagem para assistir ao vídeo no YouTube · Click the image to watch the video on YouTube.*

---

## 🇧🇷 Português

**Pragmata VR** transforma o **Pragmata** de PC (RE Engine / DirectX 12) em uma experiência completa de realidade virtual em primeira pessoa. Você enxerga pelos olhos do Hugh, mira e atira com os controles de movimento, seleciona armas com gestos no estilo *Half-Life: Alyx* e resolve o sistema de hacking da Diana diretamente com o dedo no painel 3D à sua frente.

A história, as fases, os combates, as armas e os puzzles continuam sendo os do Pragmata original — o que muda é a imersão total em VR.

> 📦 **Release 0.4.0 disponível:** baixe o instalador **PragmataVR-Setup.exe** na página de [**Releases**](https://github.com/neto1495mn-sudo/Pragmata-VR/releases/latest).

---

### ✨ Funcionalidades — Release 0.4.0

#### 👁️ Primeira pessoa e conforto em VR
- **Câmera em primeira pessoa completa** posicionada na altura real do Hugh, com ajuste de altura, avanço, escala do mundo, escala dos personagens e intensidade do 3D.
- **Horizonte nivelado** e **andar para onde você olha** (*head-oriented movement*).
- **Corpo e parceira inteligentes:** oculta o corpo/cabeça para não atrapalhar a visão em primeira pessoa e esconde a Diana apenas enquanto ela está presa nas costas do Hugh durante o gameplay — ela reaparece automaticamente em cutscenes, cenas rápidas e quando desce das costas.
- **Cenas, menus e carregamentos confortáveis:**
  - Tela inicial centralizada automaticamente ao abrir o jogo (com menus fixos no espaço, sem seguir a cabeça).
  - Câmera reta em menus e cutscenes.
  - **Tela de carregamento 360° preta** ao redor do painel de carregamento para evitar enjoo enquanto o cenário monta.

#### 🔫 Armas, mira e controles de movimento (6DoF)
- **Mão direita com a arma no controle:** mira livre em 6DoF com ajuste de inclinação, peso e coice por arma, sem chacoalhar a câmera.
- **Mão esquerda com gestos** (punho, apontar, joinha e indicador) usando os sensores de toque/gatilho/grip do OpenXR.
- **Retícula 3D alinhada ao disparo** e ajuste específico para armas especiais (arma de onda com coice próprio, laser saindo do cano, canhão LNA alinhado e britadeira com vibração contínua).
- **Vibração háptica** nos controles ao atirar, trocar arma e errar casas no hack.
- **Seletor de armas estilo *Half-Life: Alyx*:** segure **R3** para abrir a cruz de armas na mão direita, mova a mão (ou o analógico) na direção da arma desejada e solte para equipar.

#### 🧩 Hacking em VR com o dedo
- **Painel de hack 3D dedicado** posicionado no campo de visão (com distância, altura, lado e tamanho configuráveis) e fixo no espaço para não tremer junto com a mão.
- **Hacking no toque do dedo:** trace o caminho casa por casa diretamente na grade (e nos cadeados de porta) com a ponta do dedo indicador, com marcação visual do ponto de toque e aviso em vermelho + vibração ao pular uma casa.
- **Mão transparente durante o hack:** a luva esquerda fica translúcida para você enxergar a grade atrás da mão enquanto desenha, mantendo a mão da arma sólida.
- **Alvo e feixe integrados:** o alvo do hack acompanha para onde a arma aponta e o feixe azul sai direto do painel.

#### 🖥️ HUD e interface adaptados para VR
- **HUD 3D configurável:** distância, tamanho, curvatura, modo fixo na visão ou modo solto que volta suavemente para a frente ao caminhar.
- **HUD sem desfoque:** remove manchas coloridas de *blur* quando a resolução está reduzida.
- **Menu próprio dentro do headset (`Y + B`):** painel fixo no ambiente com categorias organizadas (*Resolução*, *Visão e conforto*, *HUD e textos*, *Armas*, *Hacking* e opções avançadas), sem precisar tirar o headset.
- **Correção de telas pretas e rastros** ao alterar resolução ou upscaler (DLSS / FSR / Desligado).

#### ⚡ Desempenho e motor nativo em C++
- **Módulos críticos reescritos em C++ nativo** dentro de `pragmata_vr.dll` (telas/GUI, mãos e armas, câmera e mira, controle, hack e extras) para reduzir drasticamente o tempo de quadro.
- **Otimizações de CPU/GPU integradas:** ocultação de painéis e fades ociosos, corte de sombras distantes, efeitos extras e volumes ocultos.
- **Escala de resolução em tempo real** de `50%` a `100%` direto pelo menu `Y + B`.
- **Afinidade automática segura para Xeon E5-2670 v3 (12C/24T):** aplica a máscara otimizada apenas quando detecta exatamente esse processador e topologia, mantendo intacta a afinidade original em qualquer outra CPU.

---

### 🎮 Controles (Meta Quest Touch)

| Controle | Ação |
|---|---|
| **Analógico esquerdo** | Mover o personagem |
| **Analógico direito** | Girar a câmera |
| **Grip direito** | Mirar / preparar a arma |
| **Gatilho direito** | Atirar |
| **Gatilho esquerdo** | Ação secundária / esquiva / propulsor |
| **Grip esquerdo + Grip direito** *(no hack)* | Ativar toque do dedo no painel de hack |
| **Segurar R3 + mover a mão** | Seletor rápido de armas (*estilo Alyx*) |
| **R3 (toque curto)** | Centralizar câmera |
| **L3 + R3** | Overdrive |
| **A / B / X / Y** | Botões originais do jogo |
| **Y + B juntos** | Abrir / fechar o menu do **Pragmata VR** |
| **Botão Menu (esquerdo)** | Pausa (Start) · com **Grip esquerdo**: Select |

> Os controles do Quest funcionam automaticamente mesmo sem controle físico (DualSense/Xbox) conectado ao PC.

---

### 📋 Requisitos

- **Cópia do Pragmata para PC** (`PRAGMATA.exe`, Windows x64, DirectX 12). O jogo **não** está incluído.
- **Headset PCVR com OpenXR** (Meta Quest via Virtual Desktop / Quest Link / Air Link, SteamVR OpenXR, etc.).
- **Windows 10/11 64-bit**.

---

### 📦 Instalação e Desinstalação

1. Baixe **PragmataVR-Setup.exe** na página de [**Releases**](https://github.com/neto1495mn-sudo/Pragmata-VR/releases/latest).
2. Execute o instalador. Ele detecta automaticamente a pasta do Pragmata na Steam — ou clique em **Procurar...** para escolher manualmente a pasta onde está o `PRAGMATA.exe`.
3. Clique em **Instalar** (o instalador valida todos os arquivos por SHA-256 e nunca modifica o `PRAGMATA.exe`).
4. Conecte o headset VR e abra o **Pragmata** normalmente.

**O que o instalador coloca na pasta do jogo:**
- `dinput8.dll` (REFramework compilado para Pragmata + OpenXR VR)
- `openxr_loader.dll`
- `reframework\plugins\pragmata_vr.dll` (plugin completo do mod)
- `natives\STM\PragmataVR\hand_fade_finger.tex.251111100` (textura da mão transparente no hack)
- `re2_fw_config.txt` e `reframework\data\pragmata_vr.json` (configurações padrão prontas para VR)
- `PragmataVR-Uninstall.exe` (desinstalador limpo, também disponível em *Aplicativos instalados* do Windows)

Para remover completamente o mod a qualquer momento, execute `PragmataVR-Uninstall.exe` na pasta do jogo (ou desinstale pelo Windows): os arquivos do jogo permanecem intactos e qualquer arquivo pré-existente é restaurado automaticamente.

---

### ⚠️ Aviso

Projeto feito por fã, sem vínculo ou endosso da Capcom. *Pragmata* é marca registrada da Capcom. Use por sua conta e risco e **faça backup do seu save**.

---

## 🇺🇸 English

**Pragmata VR** turns **Pragmata** on PC (RE Engine / DirectX 12) into a full first-person virtual reality experience. You see through Hugh's eyes, aim and fire with 6DoF motion controllers, switch weapons with *Half-Life: Alyx*-style gestures, and solve Diana's hacking puzzles directly with your fingertip on a 3D panel in front of you.

The story, levels, combat, weapons, and puzzles remain the original Pragmata — transformed for full VR immersion.

> 📦 **Release 0.4.0 is out:** download the **PragmataVR-Setup.exe** installer from the [**Releases**](https://github.com/neto1495mn-sudo/Pragmata-VR/releases/latest) page.

---

### ✨ Features — Release 0.4.0

#### 👁️ First-Person VR & Comfort
- **Full first-person camera** at Hugh's standing eye height, with configurable height, forward offset, world scale, character scale, and 3D depth strength.
- **Level horizon** and **head-oriented movement** (walk where you look).
- **Smart body & partner handling:** hides Hugh's head/body during gameplay and hides Diana only while attached to Hugh's back — she automatically reappears during cutscenes, short in-world scenes, and whenever she detaches.
- **Comfortable menus, cutscenes & loading:**
  - Auto-recentered title screen on launch (fixed in space, never stuck to head movement).
  - Straight camera in menus and cutscenes.
  - **360° black loading room** surrounding the loading panel to prevent motion sickness while scenes stream in.

#### 🔫 Weapons, Aiming & 6DoF Motion Controls
- **Right-hand 6DoF weapon aiming** with configurable pitch angle, weapon weight, and recoil per weapon (no camera shake).
- **Left-hand finger gestures** (fist, point, thumbs-up, trigger finger) powered by OpenXR touch/trigger/grip sensors.
- **3D aim reticle** aligned with shots, plus dedicated handling for special weapons (wave gun recoil curve, muzzle-aligned laser beam, straightened LNA cannon, and drill haptic feedback).
- **Haptic feedback** for shooting, weapon selection, and hacking step errors.
- ***Half-Life: Alyx*-style weapon wheel:** hold **R3** to open the weapon cross at your right hand, flick your hand (or stick) toward a slot, and release to equip.

#### 🧩 Fingertip VR Hacking
- **Dedicated 3D hacking panel** anchored comfortably in view (adjustable size, distance, height, and side offset) and locked in world space so it never jitters with your hand.
- **Touch-based fingertip hacking:** trace the grid path cell-by-cell (and door lock rings) with your index finger, complete with fingertip contact marker and red error highlight + haptic feedback on skipped cells.
- **See-through hacking hand:** the left glove fades transparently during hacking so you can clearly see the grid behind your hand while keeping your gun hand solid.
- **Integrated aim & beam:** hacking targets follow your weapon aim, and the blue hack beam originates directly from the panel.

#### 🖥️ VR-Adapted HUD & In-Headset Menu
- **Customizable 3D HUD:** distance, size, curvature, head-locked mode or loose mode that smoothly swings back in front of you as you walk forward.
- **Clean HUD without blur artifacts** at scaled resolutions.
- **In-headset settings menu (`Y + B`):** anchored cleanly in world space with organized sections (*Resolution*, *Vision & Comfort*, *HUD & Text*, *Weapons*, *Hacking*, and advanced toggles).
- **Upscaler & black-screen recovery** across DLSS, FSR, and Native/Off modes.

#### ⚡ Performance & Native C++ Engine
- **Performance-critical subsystems rewritten in native C++** inside `pragmata_vr.dll` (GUI, hands/weapons, camera/aim, gamepad input, hacking, and extras).
- **Built-in CPU/GPU optimizations:** skips idle fades and background UI panels, trims distant shadows, dead camera post-FX, and hidden occlusion volumes.
- **Live resolution scaling (`50%`–`100%`)** directly from the `Y + B` menu.
- **Hardware-gated CPU affinity:** automatically detects Intel Xeon E5-2670 v3 (12C/24T) for physical-core affinity while leaving all other CPUs completely untouched.

---

### 🎮 Controls (Meta Quest Touch)

| Input | Action |
|---|---|
| **Left stick** | Move |
| **Right stick** | Turn camera |
| **Right grip** | Aim / ready weapon |
| **Right trigger** | Fire |
| **Left trigger** | Secondary action / dodge / thruster |
| **Left grip + Right grip** *(while hacking)* | Fingertip touch hacking |
| **Hold R3 + move hand** | Quick weapon picker (*Alyx-style*) |
| **Short R3 click** | Recenter camera |
| **L3 + R3** | Overdrive |
| **A / B / X / Y** | Original game buttons |
| **Y + B together** | Open / close the **Pragmata VR** menu |
| **Left Menu button** | Pause (Start) · with **Left grip**: Select |

> Quest controllers work automatically even with no physical gamepad connected to the PC.

---

### 📋 Requirements

- **Pragmata for PC** (`PRAGMATA.exe`, Windows x64, DirectX 12). The game is **not** included.
- **PCVR headset with OpenXR** (Meta Quest via Virtual Desktop / Quest Link / Air Link, SteamVR OpenXR, etc.).
- **Windows 10/11 64-bit**.

---

### 📦 Installation & Uninstallation

1. Download **PragmataVR-Setup.exe** from the [**Releases**](https://github.com/neto1495mn-sudo/Pragmata-VR/releases/latest) page.
2. Run the installer. It automatically detects Pragmata on Steam — or click **Browse...** to select the folder containing `PRAGMATA.exe`.
3. Click **Install** (every file is verified with SHA-256; `PRAGMATA.exe` is never modified).
4. Connect your VR headset and launch **Pragmata** normally.

To uninstall cleanly at any time, run `PragmataVR-Uninstall.exe` in your game folder (or uninstall via Windows *Installed apps*). Original game files are untouched and any backed-up files are automatically restored.

---

### ⚠️ Notice

Fan-made project, not affiliated with or endorsed by Capcom. *Pragmata* is a trademark of Capcom. Use at your own risk and **back up your save files**.
