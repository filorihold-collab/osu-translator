# osu! Translator

**English** | [Русский](README_RU.md)

A local AI-powered chat translator for osu!lazer. Translate incoming messages and your own messages without paid APIs or subscriptions.

## Installation

1. Download `osu-Translator-Setup.exe` from [Releases](https://github.com/filorihold-collab/osu-translator/releases) once published.
2. Run the installer and select your language and installation folder.
3. Wait for the AI engine and Qwen3 4B model to download. Allow approximately 3 GB of downloads.
4. Launch osu! Translator from the desktop shortcut, if selected, or the Start menu.

## Incoming chat translation

1. Launch osu!lazer and open the in-game chat.
2. Launch osu! Translator.
3. Select your desired translation language.
4. Click **Select Region** and select the area containing incoming chat messages. Include the entire message text, but exclude the input field and unrelated interface elements.
5. Adjust the username/message boundary so that usernames are not translated. The correct position depends on your chat layout.
6. Click **Start** and wait for incoming messages to be translated.

Example: `Hey, do you want to play another map?` → `Привет, хочешь сыграть другую карту?`

## Translating your own messages

1. Configure the outgoing chat input region in the translator.
2. Select the outgoing translation language, such as English.
3. Type your message in the osu! chat input field. Do not send it yet.
4. Wait for the translated text to appear.
5. Click **Replace** to replace the original text, or **Copy** to copy the translation and paste it manually.
6. Check the translation and press Enter in osu! to send it.

Example: `Давайте сыграем карту полегче.` → `Let's play an easier map.`

## Controls

| Control | Function |
| --- | --- |
| Select Region | Select the chat capture area |
| Start | Start translation |
| Stop | Stop translation |
| Copy | Copy translated text |
| Replace | Replace text in the chat input |
| RU / EN | Switch interface language |

## Requirements

- Windows 11, x64.
- osu!lazer.
- Internet connection for initial AI downloads.
- At least 5 GB of free disk space recommended; additional temporary space may be required during installation.
- 8 GB RAM or more recommended; 16 GB is preferable for running the game and model together.
- The installer selects CUDA for NVIDIA, Vulkan for AMD/Intel, or CPU otherwise. Driver and hardware compatibility may vary.

## Troubleshooting

- Missing or incorrect text: select the chat area again and check the username boundary.
- Changed game resolution or chat layout: reconfigure capture regions.
- No translation: check the selected language, AI installation and whether translation has been started. Try Stop, then Start.
- AI download failed: check your internet connection and retry installation.
- GPU initialization failed: automatic CPU fallback is not yet implemented.

## Privacy and limitations

Translation uses a local Qwen3 4B model and llama.cpp. After the required files are installed, translation itself does not require an online AI service. OCR and AI translations may contain errors; review messages before sending them.

**Version: 0.6.2 Beta.** Full incoming/outgoing translation testing and compatibility across GPU configurations are not yet confirmed. This is an unofficial project and is not affiliated with osu!.

## Missing mouse cursor

If the mouse cursor is hidden while typing a message
and you cannot click Copy or Replace, press Alt + Tab
to switch to your desktop, then return to osu!lazer.
This may restore the mouse cursor.
