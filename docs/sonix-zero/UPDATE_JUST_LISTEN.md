> Permanent R1 firmware and FLOW: [INTERNAL_FIRMWARE_R1.md](INTERNAL_FIRMWARE_R1.md).

> Current Sport controls: playback-mode/repeat/shuffle at bottom left and the existing contextual overflow menu at bottom right. The settings shortcut and full-player redirection have been removed. KEEP MOVING remains noninteractive.

# JUST LISTEN — текущие доработки

Локальная ветка `nothing-design`. Аудиодвижок, декодеры, DSP и драйверы не менялись.

## Интерфейс

- Крупные SONIX ZERO / ZERO убраны с главной и из «Музыки». Главная сохраняет шесть
  разделов и кнопку «Сейчас играет». Треугольник этой кнопки направлен вправо.
- Собственный точечный шрифт с латиницей, кириллицей и цифрами: «Сейчас играет»,
  короткие заголовки и температура. Для длинных заголовков, других письменностей
  и увеличенного текста в общих заголовках сохраняется обычный шрифт.
  Генератор: `scripts/make-zero-dot-font.py`; таблица глифов занимает около 5 КБ.
- Заставка приложения теперь JUST LISTEN. Это векторная отрисовка без анимации,
  искусственного ожидания и постоянно выделенного экранного буфера.
- Индикатор воспроизведения в строке состояния красный в ZERO, в том числе при
  Bluetooth. Исходная цветовая индикация Classic сохранена.
- «Спорт» убран из раздела «Музыка». Выбор: настройки музыки → «Сейчас играет» →
  «Вид плеера» → «Спорт». Это четвёртый сохраняемый вариант рядом с прежними тремя.
  Кнопки входа в проигрыватель и завершённый жест открытия учитывают выбор.
- В «Спорте»: крупное время, круглая красная кнопка, точечное кольцо прогресса и отдельные
  кнопки назад/вперёд. Нижняя кнопка временно открывает полные функции проигрывателя,
  сохраняя выбор Sport. Прямой эфир показывает LIVE; недоступные переходы отключены.
  Интерфейс не блокирует выключение дисплея. Таймер Sport работает только на его экране.

## Погода

Главная ZERO показывает город, температуру, точечный символ и время данных.
Люберцы заданы по умолчанию. Настройки → оформление → «Погода»: выключатель,
ввод названия, поиск и выбор из пяти результатов с регионом и страной. На сам
виджет тоже можно нажать для открытия настроек.

Источник: [Open-Meteo](https://open-meteo.com/en/docs),
[поиск городов](https://open-meteo.com/en/docs/geocoding-api). Подпись провайдера и
CC BY 4.0 присутствует в настройках. Геолокация не используется; поиск отправляет
название города, прогноз — выбранные координаты.

Существующий HTTP/TLS-клиент, один фоновый поток на запрос; ответы ограничены
16 КБ для погоды и 32 КБ для поиска. Новых сетевых библиотек нет. Прогноз
запрашивается на главной при включённом дисплее и подключённом Wi-Fi, не чаще
одного раза в 30 минут. При отсутствии данных ошибка повторяется не чаще пяти
минут. Радио самопроизвольно не включается. Данные и выбранный город сохраняются
в существующей конфигурации `[zero_weather]`. Вместо технической надписи «кэш» показывается «Обновлено в…»; для другого дня добавляется дата. Символ погоды не перерисовывается каждую секунду.

## Первая заставка при включении

Картинка подготовлена: `artifacts/sonix-zero-r1/Bootlogo/just-listen.png`.
Копия исходника в `docs/sonix-zero/Bootlogo/just-listen.png`.

Одного dev-бинарника недостаточно для изменения картинки, которую системный
init рисует до запуска приложения. В проекте уже есть штатный выбор логотипа:

1. Скопировать папку `Bootlogo` в корень microSD.
2. На плеере открыть настройки → оформление → «Логотип загрузки».
3. Выбрать `just-listen.png`, дождаться сообщения об успешной подготовке.
4. Проверить после перезапуска.

Существующий `bootlogo_make_custom()` конвертирует картинку в baseline JPEG
`/usr/data/bootlogo.jpeg`, а существующий механизм `bootlogo_follow()` обновляет
маркер выбора логотипа в NAND. Код записи маркера не изменялся, автоматическое
применение нового логотипа не добавлялось. Откат — «По умолчанию» на той же странице.
Работа этого механизма на конкретной установленной версии требует проверки:
ранний показ реализован в `/etc/init.d/S11jpeg_display_shell` самой прошивки,
а не в подменяемом dev-приложении. Если установленная версия его не поддерживает
или HiBy появляется ещё раньше в загрузчике, подмена приложения это не исправит.
Полную прошивку для этой задачи не собирали и на устройство не устанавливали.

## Проверки и сборка

- Реальный LVGL: 480×800 и 480×720, обычная/Classic тема, разделы, диалоги,
  подписи, отсутствие карты, Sport: play/pause, переходы, эфир, возврат к полным
  функциям.
- Погода: разбор JSON, отрицательная температура, пустые/null/повреждённые ответы,
  фильтрация некорректных координат; настоящий поток UI с подставным HTTP:
  ожидание Wi-Fi, поиск города, выбор результата, получение погоды и выключение.
- Синтаксическая проверка всех 111 C-файлов GUI с производственным lv_conf,
  нативным компилятором и тестовыми объявлениями Linux eventfd/malloc/ALSA.
- На R1 и с живым HTTPS эти изменения ещё не проверены. Экранные снимки используют
  демонстрационные метаданные и погоду; это не измерения с устройства.

Docker socket из сессии недоступен. Новая MIPS-сборка запускается в обычном
Терминале Mac:

```sh
cd /path/to/sonix-zero
./scripts/build-zero-r1.sh
```

Скрипт использует прежний кеш, проверяет ELF/ABI и лишь после успеха заменяет
`artifacts/sonix-zero-r1/sonix_player`. До этой сборки там предыдущая версия
оболочки с SHA256:

```text
c083d2b9760004b7f834d6f5ac29b9298b8250535766bc731755ca85a3fa1cd3
```

Она сохранена в `artifacts/sonix-zero-r1/previous-working-shell/`.
Новый `sonix_player` копируется в корень microSD для прежнего режима dev-запуска;
он не является файлом обновления .upt.

Снимки: [главная](screenshots/home-playlists-lvgl.png),
[Спорт](screenshots/sport-lvgl.png), [погода](screenshots/weather-settings-lvgl.png),
[заставка](screenshots/splash-lvgl.png).

Дужка «Й» вынесена над полноразмерной прописной «И»; основная часть букв одинаковой высоты. Точечное кольцо Sport содержит 48 точек и перерисовывается только при изменении числа пройденных сегментов.

## Single boot image

The application startup overlay is disabled in gui_init(). JUST LISTEN is selected only through the existing system boot-logo setting. Only Bootlogo/just-listen.png is needed on the card. The identical docs and artifacts copies are source and delivery locations, not two required images. The vector preview remains available for exporting that one image.

## Unified NOW PLAYING footer

Home and Sport use zero_now_playing_create(): identical English NOW PLAYING caption, dot font, 76-pixel white pill, 38-pixel radius, right-facing red triangle, and 24-pixel bottom margin. Home opens the selected player view; Sport opens the full controls temporarily. Existing navigation callbacks and drag suppression remain. Verified at both screen heights in the LVGL checks.

Sport footer caption is KEEP MOVING; Home remains NOW PLAYING. Both use the same zero_action_pill_create() styling. Sport retains its shortcut to the full player controls.

Final Sport footer: KEEP MOVING is a noninteractive gray dot-font motto on black, without a pill or play arrow. Full player controls are reached using the separate small music-settings icon in the top-right corner. Home retains the white NOW PLAYING button.

## Sport auxiliary controls

Sport calls the existing player mode-cycle/speed and overflow-menu handlers directly, keeping its own button as the popover anchor. Icons, enabled state and source-dependent visibility mirror the existing player widgets. Spoken audio retains the existing speed control in place of queue repeat; the existing radio restrictions are preserved. No new playback-mode state, audio implementation or player-view jump is introduced. LVGL tests verify mode/menu event wiring on Sport, its own popover anchor, icon refresh and no full-player open. Source-specific menu logic is reused from player.c and syntax checked, rather than duplicated in the test backend.

Sport final alignment: heading is left-aligned at the same 24-pixel margin as track metadata and time. The back arrow is at the top-right; the shared left chevron is hidden only while Sport is shown. Transport controls form one horizontal row, with a 112-pixel play button and 136-pixel dot ring. KEEP MOVING remains noninteractive below the row.

Home footer now uses the existing queue_now_playing translation instead of hard-coded English. Russian displays the full-size Cyrillic dot-font caption; Sport retains the noninteractive KEEP MOVING motto.
