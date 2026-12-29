#pragma once
#include "console_gui.h"

namespace zfm {
inline std::vector<console::HelpTopic> helpTopics(bool ru){
    return {
        {'1',ru?"Клавиши и навигация":"Keys and navigation",ru?R"help(F1   Справка. Выберите тему стрелками и нажмите Enter.
F2   Добавить файлы в архив.
F3   Просмотреть файл. Звёздочки обозначают края заголовка. В архиве на папке — сведения об архиве.
F4   Распаковать архив, при желании по маске.
F5   Копировать или извлечь выбранное.
F6   Переместить на диске.
F7   Создать каталог и поставить на него курсор.
F8   Удалить выбранное.
После удаления по F8 курсор переходит на следующую оставшуюся строку или на предыдущую в конце списка.
F9   Открыть верхнее меню.
При щелчке мышью меню подсвечивает выбранную команду до открытия диалога.
F10  Выйти из программы.

Tab меняет панель. Enter открывает каталог или архив. В архиве Backspace поднимает на уровень выше.
Щелчок и стрелки перемещают курсор без прокрутки, пока он остаётся в видимой области. Колесо прокручивает панель под указателем на три строки за шаг, не переключая активную панель. В правом нижнем углу каждой панели показано свободное место и ёмкость диска.
Alt+F1 и Alt+F2 выбирают путь слева и справа.
Alt+H создаёт контрольные суммы, Alt+V проверяет их.
A — о программе. B — фоновые задания.

Если SSH-клиент перехватывает F1–F10, в панелях используйте цифры 1–9 и 0. Для проверки клавиш запустите zfm --key-test.)help":R"help(F1   Help. Select a topic and press Enter.
F2   Add files to an archive.
F3   View a file. Asterisks mark the ends of the title bar. On a folder inside an archive, show archive information.
F4   Extract an archive, optionally by mask.
F5   Copy or extract the selection.
F6   Move on disk.
F7   Create a directory and focus it.
F8   Delete the selection.
After F8 deletes the current item, the cursor moves to the next remaining row or to the previous one at the end of the list.
F9   Open the top menu.
Clicking a menu item highlights the selected command before its dialog opens.
F10  Quit.

Tab switches panels. Enter opens a folder or archive. Backspace goes up one level inside an archive.
Clicks and arrow keys move the cursor without scrolling while it stays in view. The wheel scrolls the panel under the pointer by three rows per notch without switching the active panel. Each panel shows free space and drive capacity in its lower right corner.
Alt+F1 and Alt+F2 choose the left and right paths.
Alt+H creates checksums. Alt+V verifies them.
A opens About. B shows background jobs.

If your SSH client intercepts F1–F10, use 1–9 and 0 in the panels. Run zfm --key-test to inspect the keys received.)help"},
        {'2',ru?"CRC32 и контрольные суммы":"CRC32 and checksums",ru?R"help(F9 → Команда → Создать контрольные суммы (Alt+H)

1. На диске выберите файл или каталог. Несколько файлов отметьте пробелом. Для содержимого архива сначала извлеките файлы клавишей F5.
2. Нажмите Alt+H. Стрелками ↑ ↓ выберите CRC32. Клавиша Home переходит к CRC32 в начале списка.
3. Для одного общего списка оставьте оба режима раздельной записи выключенными. Нажмите Enter и подтвердите имя Checksums.sfv.
4. Нажмите F3 на Checksums.sfv, чтобы увидеть рассчитанные значения. Enter запускает проверку.

Tab или ← → меняют блок. В параметрах ↑ ↓ выбирают строку, пробел меняет флажок. Можно сохранить отдельный файл для каждого исходного файла или каждого каталога. Unix-формат использует LF и прямой слеш.

В новом профиле выбран SHA1 (Checksums.sha1). Последний выбор сохраняется. В меню F9 → Настройки → Алгоритм контрольных сумм можно сменить его заранее.
Также доступны MD5, SHA224, SHA256, SHA384, SHA512, SHA3-224/256/384/512 и BLAKE3.)help":R"help(F9 → Command → Create checksums (Alt+H)

1. Select a file or directory on disk. Use Space to mark multiple files. For files inside an archive, extract them with F5 first.
2. Press Alt+H and select CRC32 with ↑ ↓. Home jumps to CRC32 at the top of the list.
3. For one combined list, leave both separate-file options off. Press Enter and confirm Checksums.sfv.
4. Press F3 on Checksums.sfv to view the calculated values. Enter starts verification.

Tab or ← → switches sections. In the options, ↑ ↓ selects a row and Space toggles it. You can write one list per file or per directory. Unix format uses LF and forward slashes.

New profiles use SHA1 (Checksums.sha1). The last choice is saved. To change it in advance, use F9 → Settings → Checksum algorithm.
Other choices include MD5, SHA224, SHA256, SHA384, SHA512, SHA3-224/256/384/512 and BLAKE3.)help"},
        {'3',ru?"Проверка контрольных сумм":"Verify checksums",ru?R"help(F9 → Команда → Проверить контрольные суммы (Alt+V)

Установите курсор на Checksums.sfv, Checksums.sha1 или другой список сумм и нажмите Enter. Если при нажатии Alt+V список не выбран, укажите путь к нему.

OK — значение совпало.
BAD — файл найден, но сумма отличается.
MISSING — исходный файл или список не найден.
ERROR — неверная строка, ошибка чтения или изменение файла во время расчёта. Рядом указан номер строки.

При создании и проверке списков видны объём, скорость и процент. Esc отменяет расчёт внутри файла. В отчёте видны результаты по каждому файлу. CRC32 записывается в формате SFV (имя файла и сумма), старые списки FM читаются. Для SHA3 и BLAKE3 используйте предложенные расширения.

Сверху показаны число списков и типы сумм. «Проверено» включает совпадения и расхождения. В «Не проверено» отдельно учтены отсутствующие файлы, ошибки и пропуски (SKIP) из-за отсутствия сумм или ограничения размера.

Enter или щелчок по файлу сумм сразу открывает окно проверки. Для группы списков выберите F9 → Команда → Проверить контрольные суммы и подтвердите маску *.sha или замените её, например на *.sha;*.sfv. Поиск идёт в выбранном каталоге. При поиске по маске программа пропускает файлы больше 2 МиБ и отмечает их в отчёте. Большой список можно открыть напрямую. Если программа не нашла ни одной корректной суммы, она пометит файл как неподходящий.

В строке активного файла видны индикатор и процент. F2 переключает фильтр ошибок, ↑ ↓ и PgUp/PgDn прокручивают отчёт, ← → показывают длинные строки, End возвращает к новым результатам. Esc останавливает расчёт, повторное нажатие закрывает окно. В файле .sha запись из 40 шестнадцатеричных цифр означает SHA1.

Пути отсчитываются от папки списка.

Для проверки целостности самого архива выберите «Проверить архив» в меню «Команда». Внешний файл сумм для этого не нужен.)help":R"help(F9 → Command → Verify checksums (Alt+V)

Select Checksums.sfv, Checksums.sha1 or another checksum list and press Enter. If no list is selected when you press Alt+V, enter its path.

OK means the checksum matches.
BAD means the file exists but its checksum differs.
MISSING means a file or the list is missing.
ERROR means a malformed line, a read failure or a file changed while hashing. The number identifies the line.

Creation and verification show bytes, speed and progress. Esc cancels during a file. The report shows each file as it completes. CRC32 uses SFV order (filename then checksum). Legacy FM lists remain readable. Use the suggested extensions for SHA3 and BLAKE3.

The header shows the list count and checksum types. Checked includes matches and mismatches. Not checked covers missing files, errors and lists skipped (SKIP) because they contain no valid sums or exceed the size limit.

Press Enter or click a checksum file to start verification. For a batch, choose F9 → Command → Verify checksums and accept the default mask *.sha or change it to another pattern such as *.sha;*.sfv. Matching is limited to the specified directory. Mask searches skip and report files over 2 MiB. Open larger lists directly. Files without a valid checksum entry are flagged in the report.

The active row shows a spinner and percentage. F2 toggles the issue filter, ↑ ↓ and PgUp/PgDn scroll, ← → reveal long lines and End follows new results. Esc stops verification. Press it again to close. In .sha files a 40-digit hexadecimal digest identifies SHA1.

Paths are relative to the list's directory.

To check the archive itself, choose Test archive in the Command menu. This does not require an external checksum list.)help"},
        {'4',ru?"Панели, сортировка и фильтр":"Panels, sorting and filters",ru?R"help(F9 → Левая панель или Правая панель

Выбор диска меняет путь в нужной панели. Формат списка переключает полный и краткий вид.
Порядок сортировки можно задать отдельно слева и справа. Выберите имя, размер или дату. Флажок «Обратный» меняет направление.
Фильтр отбирает файлы по части имени. Для сброса оставьте поле пустым. «Перечитать панель» обновляет список.

Home и End переходят к началу и концу, PgUp и PgDn — на страницу. В меню ← → меняют раздел, ↑ ↓ перемещают курсор по кругу. Esc закрывает меню.)help":R"help(F9 → Left panel or Right panel

Select drive changes the panel path. Listing format switches between full and brief views.
Set Sort order independently for each panel. Choose name, size or date. Reverse changes direction.
Filter matches part of a name. Leave it empty to clear the filter. Reread panel refreshes the listing.

Home and End jump to the beginning and end. PgUp and PgDn move one page. In menus, ← → switches headings and ↑ ↓ wraps through items. Esc closes the menu.)help"},
        {'5',ru?"Выделение и маски":"Selection and masks",ru?R"help(Пробел меняет отметку. Insert меняет отметку и передвигает курсор вниз. Shift+↑ и Shift+↓ отмечают файлы подряд.

F9 → Команда
Выделить по маске и Снять выделение по маске работают с именами в активной панели. Звёздочка * означает любую последовательность, ? — один символ.
Инвертировать выбор меняет отметки на противоположные. Выделить всё и Снять выделение со всех действуют на весь список.

F4 и F5 при распаковке позволяют отобрать несколько типов файлов. Например, *.txt;*.pdf оставит только тексты и PDF.)help":R"help(Space toggles a mark. Insert toggles it and moves down. Shift+↑ and Shift+↓ mark a range.

F9 → Command
Select by mask and Unselect by mask work on names in the active panel. An asterisk * matches any sequence and ? matches one character.
Invert selection toggles the marks. Select all and Unselect all apply to the entire listing.

When extracting with F4 or F5, use a mask such as *.txt;*.pdf to include only text and PDF files.)help"},
        {'6',ru?"Файлы и каталоги":"Files and directories",ru?R"help(F9 → Файл

F3 открывает просмотр, F5 копирует, F6 перемещает. Для копирования выберите каталог назначения во второй панели и вернитесь к исходным файлам клавишей Tab.
Чтобы сменить имя, выберите «Переименование» в меню «Файл». F7 создаёт каталог, F8 удаляет выбранное с диска. В настройках можно включить подтверждение удаления.

В архиве F3 открывает файл до 10 МиБ. Для изменения файла сначала извлеките его, отредактируйте на диске и добавьте обратно клавишей F2.)help":R"help(F9 → File

F3 opens the viewer, F5 copies and F6 moves. Open the destination directory in the opposite panel and press Tab to return to the source files.
Use Rename in the File menu to change a name. F7 creates a directory. F8 deletes the selection from disk. Enable Delete confirmation in Settings to get a prompt.

Inside an archive, F3 previews a file up to 10 MiB. To edit it, extract it, edit it on disk and add it back with F2.)help"},
        {'7',ru?"Упаковка и шифрование":"Packing and encryption",ru?R"help(F9 → Команда → Добавить в архив (F2)

Отметьте файлы и каталоги, нажмите F2 и задайте имя архива. Добавление в существующий архив создаёт новый снимок при наличии изменений.

F9 → Настройки → Движок упаковки
ZPAQ 7.15 поддерживает уровни 0–5. Уровень 0 оставляет дедупликацию без сжатия. Для метода 6 (m4.5) выберите zpaqfranz. Подсказка к каждому методу есть в «Уровень сжатия».

Параметры ZPAQ → Упаковка
Число потоков и размер блока влияют на расход памяти. Чтобы защитить новый архив, включите шифрование до F2 и введите пароль дважды.

Оставьте «Сохранять невыбранные файлы» включённым, если пополняете архив отдельными файлами. Иначе остальные записи будут отмечены удалёнными.)help":R"help(F9 → Command → Add to archive (F2)

Mark files or directories, press F2 and enter an archive name. Updating an existing archive creates a snapshot when there are changes.

F9 → Settings → Packing engine
ZPAQ 7.15 supports levels 0–5. Level 0 keeps deduplication without compression. Choose zpaqfranz for method 6 (m4.5). Compression level explains each method.

ZPAQ options → Packing
Threads and block size affect memory use. To protect a new archive, enable encryption before F2 and enter the password twice.

Keep files outside selection enabled for incremental additions. Turning it off marks unselected entries as deleted.)help"},
        {'8',ru?"Распаковка и тома":"Extraction and volumes",ru?R"help(F9 → Команда → Извлечь из архива (F4)

F4 на архиве извлекает его содержимое. Для отдельных файлов нажмите Enter на архиве, отметьте нужные файлы и нажмите F5.
В диалоге задайте каталог назначения. Нажмите Tab, чтобы перейти к маске. Пустая маска пропускает все файлы. Нажмите Enter для запуска или Esc для отмены.

ZPAQ хранит время изменения в UTC с точностью до секунды. В другом часовом поясе местное время может выглядеть иначе. Включите «Восстанавливать даты каталогов» в параметрах ZPAQ, чтобы вернуть записанные даты вложенных и пустых папок. При извлечении по маске даты получают вновь созданные родительские папки. Время создания и последнего доступа из архива не восстанавливается. При обычном копировании сохраняются доли секунды в пределах точности файловой системы, в Windows также сохраняется время создания.

При копировании и распаковке справа от имени показана скорость за последнюю секунду. Единицы меняются автоматически. При копировании учитываются переданные байты, при распаковке — обработанные блоки ZPAQ. В окне прогресса Enter, Esc, F10 или щелчок по кнопке «Отмена» открывают подтверждение. По умолчанию выбрано «Нет». Стрелки или Tab переключают ответ. Enter подтверждает выбор, Esc продолжает операцию. Уже скопированные файлы остаются на диске.

После изменения размера терминала окно операции и обе панели перерисовываются автоматически. Раз в минуту экран обновляется полностью. FM проверяет размер каждого временного файла перед заменой. Для повторного чтения включите «Проверять файлы после записи (SHA1)» в разделе «Распаковка и поиск». Проверка добавляет один проход по распакованным данным и по умолчанию выключена. При несовпадении суммы файлы текущей операции не заменяются. Для сверки с исходными файлами используйте независимый список SHA1 и Alt+V.

При распаковке внизу слева виден обработанный объём, справа — процент по текущему архиву. В узком окне общий объём скрыт. Из-за общих блоков объём обработки может отличаться от суммы размеров файлов.

Параметры ZPAQ → Распаковка и поиск
Для part001.zpaq, part002.zpaq и следующих частей укажите три цифры. Поместите тома в один каталог и откройте первый. Тома доступны для чтения.
Здесь же настраиваются даты каталогов, отображение дисков, запоминание паролей и извлечение потоков NTFS в Windows.)help":R"help(F9 → Command → Extract archive (F4)

Press F4 on an archive to extract its contents. To extract individual files, open it with Enter, mark files and press F5.
Enter a destination and use Tab to reach the mask field. Leave it empty to include everything. Enter starts extraction and Esc cancels.

ZPAQ stores modification times in UTC to the second. Local times may look different in another time zone. Enable “Restore directory timestamps” in ZPAQ options to restore recorded times for nested and empty folders. Filtered extraction also restores newly created parent folders. Archives do not restore creation or last access times. Ordinary copies retain fractional seconds where supported and preserve creation times on Windows.

Copy and extraction dialogs show the transfer rate over the last second beside the name. Units adjust automatically. Copying measures bytes transferred, extraction measures ZPAQ block processing. In the progress window, Enter, Esc, F10 or clicking Cancel asks for confirmation. No is selected by default. Use the arrow keys or Tab to change the answer. Enter confirms it and Esc resumes the operation. Completed copies remain on disk.

The progress window and panels redraw on resize and refresh once a minute. FM checks each staged file size before replacement. Enable “Verify written files (SHA1)” under Extraction and search to read the output back. This optional extra pass is off by default. A mismatch stops the current batch before replacement. Use Alt+V with an independent SHA1 list to compare against the original files.

During extraction the lower left shows the data processed and the right shows the percentage for the current archive. Narrow windows omit the total. Shared blocks can make the workload differ from the combined file sizes.

ZPAQ options → Extraction and search
For part001.zpaq, part002.zpaq and subsequent volumes, set the digit count to three. Place all volumes together and open the first. Volumes are read-only.
This section also controls directory dates, drive masking, password retention and NTFS stream extraction on Windows.)help"},
        {'9',ru?"История и восстановление":"History and recovery",ru?R"help(F9 → Команда → История архива

В настройках откройте «Параметры ZPAQ» → «История». Включите «Показывать все версии». Откройте архив и выберите папку с номером или датой снимка.
По умолчанию видны изменения этой версии. Включите полные снимки, чтобы увидеть всё дерево на выбранную дату. Нажмите F5 для извлечения.

В обычном режиме F8 в архиве помечает записи удалёнными в новом снимке. Старые версии сохраняются. Чтобы взять прежнюю версию за основу нового обновления, включите откат при обновлении архива и выберите версию при упаковке.)help":R"help(F9 → Command → Archive history

In Settings, open ZPAQ options → History and enable Show all versions. Open the archive and choose a folder by snapshot number or date.
By default, each folder lists changes in that version. Enable full snapshots to see the entire tree at that date. Press F5 to extract.

In normal archive view, F8 records a deletion in a new snapshot. Earlier versions remain available. Enable rollback when updating to choose a previous version as the starting point for an update.)help"},
        {'0',ru?"Проверка архива и поиск текста":"Test archives and find text",ru?R"help(F9 → Команда → Проверить архив

Выберите архив на диске или откройте его. Команда проверяет данные архива без извлечения в выбранный каталог.

F9 → Команда → Найти текст в архиве
Введите точную строку в UTF-8. Учитывается регистр букв. Результат — список файлов, содержащих этот текст. Поиск работает с текущим состоянием индексного архива.
Если поиск выключен, откройте «Настройки» → «Параметры ZPAQ» → «Распаковка и поиск».)help":R"help(F9 → Command → Test archive

Select an archive on disk or open it. This checks archive data without extracting files to the destination panel.

F9 → Command → Find text in archive
Enter an exact UTF-8 string. The search is case-sensitive and lists files containing that string in the current state of an indexed archive.
Enable it under Settings → ZPAQ stores modification times in UTC to the second. Local times may look different in another time zone. Enable “Restore directory timestamps” in ZPAQ options to restore recorded times for nested and empty folders. Filtered extraction also restores newly created parent folders. Archives do not restore creation or last access times. Ordinary copies retain fractional seconds where supported and preserve creation times on Windows.

Copy and extraction dialogs show the transfer rate over the last second beside the name. Units adjust automatically. Copying measures bytes transferred, extraction measures ZPAQ block processing. In the progress window, Enter, Esc, F10 or clicking Cancel asks for confirmation. No is selected by default. Use the arrow keys or Tab to change the answer. Enter confirms it and Esc resumes the operation. Completed copies remain on disk.

The progress window and panels redraw on resize and refresh once a minute. FM checks each staged file size before replacement. Enable “Verify written files (SHA1)” under Extraction and search to read the output back. This optional extra pass is off by default. A mismatch stops the current batch before replacement. Use Alt+V with an independent SHA1 list to compare against the original files.

During extraction the lower left shows the data processed and the right shows the percentage for the current archive. Narrow windows omit the total. Shared blocks can make the workload differ from the combined file sizes.

ZPAQ options → Extraction and search.)help"},
        {'B',ru?"Фоновые задания и настройки":"Background jobs and settings",ru?R"help(F9 → Настройки → Параметры ZPAQ → Дополнительно

Включите фоновую упаковку и извлечение. Нажмите B или выберите «Команда» → «Фоновые задания». Выберите задание и нажмите Enter для запроса отмены.
По умолчанию отмена отбрасывает незавершённое обновление. Если отключить эту настройку, уже обработанные файлы могут попасть в частичный снимок.

F9 → Настройки
Выберите цветовую схему и язык интерфейса. «Сохранить настройки» записывает профиль zfm.ini. В «О программе» показаны версии движков и сборки.

Z-PAQ File Manager (ZPAQ-fm) · © nr084
Спасибо Matt Mahoney за ZPAQ и Franco Corbelli за zpaqfranz.)help":R"help(F9 → Settings → ZPAQ options → Advanced

Enable background packing and extraction. Press B or choose Command → Background jobs. Select a job and press Enter to request cancellation.
By default, cancellation discards an incomplete update. If you disable this option, completed files may be committed in a partial snapshot.

F9 → Settings
Choose the color scheme and interface language. Save settings writes the zfm.ini profile. About shows the engine versions and build information.

Z-PAQ File Manager (ZPAQ-fm) · © nr084
Thanks to Matt Mahoney for ZPAQ and Franco Corbelli for zpaqfranz.)help"}
    };
}
}
