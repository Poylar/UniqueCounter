# Drop Counter (UniqueCounter)

Плагин для [POE2Fixer](https://github.com/POEFixer) (Path of Exile 2). Считает уникальные предметы и дорогую валюту, которые выпали на карте, даже если их скрывает лут-фильтр. Показывает цены, тиры, историю карт и графики.

*Plugin for POE2Fixer. Counts the uniques and high-tier currency that drop on each map, even ones your loot filter hides, with prices, tiers, map history and charts. English and Russian interface.*

![Окно плагина](../docs/hud.png)

![Статистика](../docs/stats.png)

Скриншоты сделаны на тестовых данных. *Screenshots use sample data.*

## Установка / Install

1. POE2Fixer → **Plugins → Plugin Manager → Add from GitHub**.
2. Вставьте адрес / paste the address: `https://github.com/Poylar/UniqueCounter`

Новые версии появляются там же, в Plugin Manager; настройки и история при обновлении сохраняются. *Updates arrive in the Plugin Manager; settings and history are kept.*

Вручную: распакуйте `UniqueCounter.zip` из [последнего релиза](https://github.com/Poylar/UniqueCounter/releases/latest) в папку POE2Fixer. *Manually: extract the zip into the POE2Fixer folder.*

## Что считается

- Все уникальные предметы и валюта из списка: Mirror of Kalandra, Hinekora's Lock, Divine, Chaos, Perfect Chaos, Perfect Exalted, Perfect Jeweller's Orb. Список меняется в настройках, у каждой строки свои уведомление и звук.
- Нужные уникальные можно вписать по имени: о них плагин сообщает всегда, со звуком. Свои звуки (.wav, .mp3) кладутся в `Plugins\UniqueCounter\config\sounds`.
- Считается то, что упало на землю на карте, подобрано оно или нет. В городе и убежище счёт стоит.
- Тиры уникальных зависят от цены: T1 от 1 div, T2 от 20 ex, T3 от 2 ex, T4 дешевле. Пороги меняются в настройках.
- Плагин читает только то, что уже загрузил клиент игры. К серверам игры он не обращается, цены загружает сам POE2Fixer.

Если счёт неверный, приложите к [issue](https://github.com/Poylar/UniqueCounter/issues) файл `Plugins\UniqueCounter\config\events.log`.

## Сборка / Build

Нужны Visual Studio 2022 (C++) и Node.js:

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1
```

Скрипт скачивает SDK из репозиториев POEFixer, запускает тесты и собирает `x64\UniqueCounter.zip`. Релиз выходит сам после отправки тега `vX.Y.Z`, совпадающего с версией в `UniqueCounter.cpp`.

SDK, Dear ImGui, stb_image и каталог зон принадлежат их авторам и в этот репозиторий не входят.
