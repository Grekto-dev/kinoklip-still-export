# Current Frame as Still para o Kinoklip

Adiciona **File → Export → Current Frame as Still…** ao Kinoklip instalado por Flatpak. Exporta o frame do playhead como imagem, na resolução da timeline, com todas as faixas, efeitos, correções de cor, transformações e títulos.

O Kinoklip não é modificado nem recompilado. As atualizações oficiais (`flatpak update`) continuam normais.

## Uso

- **Menu:** File → Export → Current Frame as Still…
- **Atalho:** campo *Shortcut* na própria janela. Ele é gravado ao fechar a janela, mesmo com Cancelar. Teclas já usadas por outro comando são recusadas, com o nome do comando.
- **Formatos:** PNG e TIFF (sem perdas) e JPEG (qualidade ajustável).
- **Transparência:** áreas vazias saem pretas, como no viewer. A opção *Keep transparency* aparece quando o frame tem transparência.
- Pasta, formato e atalho são lembrados. O nome sugerido usa a timeline e o timecode da tela.
- Se a timeline estiver tocando, a reprodução para e o frame é exportado.

O atalho não aparece em Keyboard Shortcuts do Kinoklip, porque essa lista não aceita comandos externos.

## Manutenção

| Comando | O que faz |
|---|---|
| `kk-still status` | Confere versão, comandos, plugin, módulo e o último início. Código 1 se algo pede atenção |
| `kk-still install` | Instala ou repara. Pode ser repetido |
| `kk-still uninstall` | Remove tudo. `--keep-settings` preserva atalho, pasta e formato |
| `kk-still reset` | Religa o módulo depois que a proteção contra travamento o desligou |

Feche o Kinoklip antes de `install` e `uninstall`.

**Depois de uma atualização do Kinoklip não é preciso fazer nada.** Se algo mudar, o próprio Kinoklip mostra um aviso ao abrir.

Só para desligar sem remover: desmarque o plugin em Workspace → Plugins….

## Arquitetura

1. **Plugin de script `local.still-export`** (`script-plugin/`): usa a API oficial de plugins (`api: 1`). Chama `session.info` (posição do playhead) e `frame.export` (renderização), os mesmos comandos da CLI e do MCP. Só lê o projeto. Sozinho, já funciona em Workspace → Scripts, em PNG.
2. **Módulo Qt `kkstillexport`** (`qt-module/`): plugin "generic" do Qt, feito só com API pública do Qt. Põe o item no menu, cuida do atalho e mostra a janela. Não chama código C++ do Kinoklip: acha os menus pelos identificadores dos comandos.
3. **Override do Flatpak** deste usuário: `QT_QPA_GENERIC_PLUGINS` e `QT_PLUGIN_PATH` carregam o módulo. O valor original de `QT_PLUGIN_PATH` é mantido no início.

A exportação roda dentro da janela aberta de propósito. Pela CLI sem tela, o Kinoklip renderiza na CPU e pula efeitos que exigem GPU, como o Vignette.

### O que acontece quando o Kinoklip muda

| Situação | Comportamento |
|---|---|
| Ganha um comando próprio equivalente | O item não é adicionado, um aviso sugere `kk-still uninstall` |
| Menus irreconhecíveis | Nada é adicionado, um aviso indica o menu Scripts |
| `session.info` ou `frame.export` incompatíveis | A exportação se recusa, com a causa. `install` também recusa |
| Um comando novo usa a mesma tecla | O comando do Kinoklip fica com ela |
| Módulo ausente ou corrompido, ou Qt 7 | O Qt ignora o módulo e o Kinoklip abre normalmente |
| O app cai enquanto o item é adicionado | O módulo fica desligado naquela versão até `kk-still reset` |

O reconhecimento de um comando nativo é por nome (still, ou exportar/salvar frame/imagem no menu Export). Um nome muito diferente não seria detectado, e os dois itens conviveriam.

## Arquivos

| Caminho | Conteúdo |
|---|---|
| `/media/pedro/HDD/Projetos/Kinoklip/kinoklip-still-export/` | Código-fonte, testes, este documento |
| `/home/pedro/.local/share/kinoklip-still-export/` | Cópia instalada, independente do HDD |
| `/home/pedro/.local/bin/kk-still` | Link para o gerenciador |
| `/home/pedro/.local/share/flatpak/overrides/org.kinoklip.Kinoklip` | As duas variáveis |
| `/home/pedro/.var/app/org.kinoklip.Kinoklip/data/kinoklip/Kinoklip/plugins/local.still-export/` | Plugin instalado pelo Kinoklip |
| `/home/pedro/.var/app/org.kinoklip.Kinoklip/data/kinoklip-still-export/` | `settings.ini`, `status.json`, `still-export.log` |

No `Kinoklip.conf` só entra a chave que o próprio Kinoklip grava ao ligar um plugin.

## Limitações

- 8 bits por canal: é o que `frame.export` entrega.
- `QT_PLUGIN_PATH` no override tem precedência sobre o do aplicativo. Se uma versão futura mudar esse valor, `kk-still status` acusa e `kk-still install` corrige.
- Vale para o Flatpak deste usuário. AppImage e outras instalações não são cobertas.
- Os textos da janela estão em inglês, como a interface do Kinoklip.

## Compilar e testar

```sh
sh qt-module/build.sh     # sem root; baixa os cabeçalhos do Qt 6.4 com apt-get download
./kk-still install
```

O módulo usa o Qt 6.4 de propósito: o Qt aceita plugins compilados com uma versão 6.x anterior à dele, então não é preciso recompilar quando o runtime avança dentro do Qt 6.

`tests/gui_test.py` dirige o Kinoklip real num perfil descartável, num Xephyr em `:9`, e compara os pixels com um render da página Deliver. Precisa de Xephyr, metacity, python-xlib, numpy e Pillow, do projeto de teste e do render de referência em `$T` (veja `tests/env.sh`).

Licença: GPL-3.0-or-later, a mesma do Kinoklip.
