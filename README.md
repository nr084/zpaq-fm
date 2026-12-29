<img src="assets/zfm-icon.png" width="84" alt="ZPAQ-fm">

# Z-PAQ File Manager

[Русский](README.md) · [English](README.en.md) · **ZPAQ-fm 1.0** · © 2026 nr084

Двухпанельный файловый менеджер для Windows, Linux и macOS. Откройте архив ZPAQ как папку, выделите файлы и скопируйте их во вторую панель. Оба движка встроены в программу.

![Архив и папка назначения](docs/images/archive-ru.png)

## Скачать ZPAQ-fm 1.0

| Система | Архитектура | Скачать |
|---|---|---|
| Windows | x64 | [zfm-x64.exe ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm-x64.exe) |
| Windows | ARM64 | [zfm-arm64.exe ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm-arm64.exe) |
| Windows | x86 | [zfm-x86.exe ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm-x86.exe) |
| macOS | Intel + Apple Silicon | [ZPAQ-fm-macos-universal.dmg ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/ZPAQ-fm-macos-universal.dmg) |
| Ubuntu / Debian | amd64 | [zfm_1.0_amd64.deb ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm_1.0_amd64.deb) |
| Ubuntu / Debian | arm64 | [zfm_1.0_arm64.deb ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm_1.0_arm64.deb) |
| RHEL / Fedora | x86_64 | [zfm-1.0-1.x86_64.rpm ↓](https://github.com/nr084/zpaq-fm/releases/download/v1.0/zfm-1.0-1.x86_64.rpm) |

[Сайт](https://nr084.github.io/zpaq-fm/) · [SHA-256](https://github.com/nr084/zpaq-fm/releases/download/v1.0/Checksums.sha256) · [BSD-2-Clause](LICENSE)

## Первый запуск

- **Windows** — запустите EXE для x64, x86 или ARM64 из терминала.
- **Linux** — установите DEB для amd64 или arm64 либо RPM для x86_64. Выполните `zfm`.
- **macOS** — откройте DMG, скопируйте `zfm` в свой каталог и выполните `./zfm` в Terminal. Один файл подходит для Intel и Apple Silicon.

## Работа с архивом

1. В одной панели откройте каталог назначения. Нажмите Tab и найдите архив во второй панели.
2. Нажмите Enter на файле .zpaq. Стрелками выберите файл, пробелом отметьте несколько.
3. Нажмите F5 для копирования выбранного или F4 для распаковки. В поле маски можно указать `*.txt;*.pdf`.
4. Чтобы создать или дополнить архив, выделите исходные файлы и нажмите F2. Для просмотра истории откройте меню F9.

| Клавиша | Действие |
|---|---|
| F1 / F3 | Справка / просмотр |
| F6 / F7 / F8 | Перенести / создать каталог / удалить |
| F9 / F10 | Меню / выход |
| Tab / Esc | Сменить панель или поле / отменить |

![Распаковка по маске](docs/images/extract-ru.png)

## Движки и история

По умолчанию выбран классический ZPAQ 7.15 с уровнями 0–5. Уровень 0 оставляет дедупликацию без сжатия. При выборе zpaqfranz 66.1 доступен дополнительный метод 6 (m4.5). Оба варианта записывают ZPAQ. Для выборочного извлечения движок читает нужные блоки. Небольшой файл может потребовать распаковки целого блока.

![О программе](docs/images/about-ru.png)

## Контрольные суммы

В меню F9 выберите создание контрольных сумм. По умолчанию получится `Checksums.sha1`. Можно создать общий список, отдельные списки по каталогам или файл рядом с каждым исходником. Для CRC32 используется формат SFV и имя `Checksums.sfv`. Для SHA3-256 получится `Checksums.sha3-256`. Старые списки с прописными расширениями читаются.

## Командная строка

```
zfm --version
zfm --add backup.zpaq notes.txt
zfm --list backup.zpaq
zfm --test backup.zpaq
zfm --history backup.zpaq
zfm --extract backup.zpaq out
zfm --rollback backup.zpaq 1 restored
zfm --checksum-create SHA1 Checksums.sha1 notes.txt
zfm --checksum-verify Checksums.sha1
```

Команда --rollback извлекает версию в указанный каталог, сохраняя архив. Команда --repair пока только читает список файлов. Код 2 при проверке сумм означает ошибку. Для диагностики клавиш SSH запустите zfm --key-test.

## Настройки и ограничения

В Windows файл zfm.ini находится рядом с EXE. В Linux используется каталог программы, если он доступен для записи. В остальных случаях Linux и macOS используют $XDG_CONFIG_HOME/zpaq-fm/zfm.ini или ~/.config/zpaq-fm/zfm.ini. Сменить тему можно через переменную ZPAQ_THEME со значением norton, green, amber или mono.

При упаковке менеджер загружает отдельный файл в память целиком. Максимальный размер одного входного файла составляет 2 147 479 540 байт. Это ограничение текущей реализации записи. Для чтения крупных архивов этот предел не применяется.

## Версия 1.0

Две панели, выбор движка, история, распаковка по маске и проверка сумм. Обновлены название, значок Windows и регистр автоматически создаваемых имён. Формат ZPAQ сохранён.

## Благодарности

Спасибо Мэтту Махони (Matt Mahoney) за создание [ZPAQ](https://github.com/zpaq/zpaq) и библиотеки libzpaq, а Франко Корбелли (Franco Corbelli) — за развитие [zpaqfranz](https://github.com/fcorbelli/zpaqfranz) и метод сжатия m4.5.

[NOTICE.txt](NOTICE.txt)
