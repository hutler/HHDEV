# HHDEV 1.0.1

**Высокие каблуки для Unreal Engine 5.8.4** · Win64 · C++20 · [MIT](LICENSE)

HHDEV меняет обувь на анимированном персонаже. Профиль пары задаёт посадку, угол стопы и точки опоры. Плагин сохраняет длины костей и корректирует положение ног и таза. Рост меняется визуально, камера и игровые объёмы остаются прежними.

[Скачать 1.0.1](https://github.com/hutler/HHDEV/releases/tag/v1.0.1) · [Демо, 1080p · 38 с](https://github.com/hutler/HHDEV/releases/download/v1.0.1/HHDEV-1.0.1-Demo.mp4) · [Сравнение 1.0.0 и 1.0.1 · 8,5 с](https://github.com/hutler/HHDEV/releases/download/v1.0.1/HHDEV-1.0.1-Comparison.mp4)

[Изменения 1.0.1 и результаты регрессии](docs/HHDEV-1.0.1.md) · [Руководство](docs/HHDEV-Integration.md) · [Протокол испытаний](docs/HHDEV-TestProtocol.md)

[![Демонстрация HHDEV 1.0.1 в HeelLab](docs/HHDEV-Demo.gif)](https://github.com/hutler/HHDEV/releases/download/v1.0.1/HHDEV-1.0.1-Demo.mp4)

В версии 1.0.1 исправлен излом голени при подъёме по ступеням. В [сравнении](https://github.com/hutler/HHDEV/releases/download/v1.0.1/HHDEV-1.0.1-Comparison.mp4) слева показана версия 1.0.0, справа — 1.0.1. Стоп-кадр соответствует отметке 14,8 с в демо.

## Как запустить

Для знакомства с посадкой откройте [Editor/index.html](Bench/HeelLab/Editor/index.html) из распакованного комплекта в браузере. Выберите риг и модель, измените контрольные точки и экспортируйте JSON. После правок проверьте профиль в UE.

Для стенда нужны Unreal Engine 5.8.4 с шаблонами персонажей Epic, Visual Studio 2022 с MSVC x64, Windows SDK и PowerShell 7. В корне проекта укажите путь к своей установке UE и запустите команды.

```powershell
$ue = 'C:\Program Files\Epic Games\UE_5.8'
$lab = (Resolve-Path .\Bench\HeelLab).Path
pwsh -NoProfile -File "$lab/Run.ps1" -EngineRoot $ue -PrepareOnly
if ($LASTEXITCODE) { throw 'Ошибка сборки HeelLab' }
& "$ue/Engine/Binaries/Win64/UnrealEditor.exe" "$lab/HeelLab.uproject" /Engine/Maps/Entry -game -HeelMotion -HeelWorld -fps=60 -UseFixedTimeStep
```

В этом режиме стенд сам меняет сцены. Для ручной примерки уберите `-HeelMotion -HeelWorld`. Клавиши **1–4** выбирают пару, **0** показывает все варианты, **V** меняет ракурс, **пробел** переключает сгибание.

## Состав и границы поддержки

| Компонент | Возможности версии 1.0 |
|---|---|
| [HHDEVRuntime](Bench/HeelLab/Plugins/HHDEV/Source/HHDEVRuntime) | Ядро посадки, адаптер UE, смена обуви, контакты, взаимодействия и три уровня детализации |
| [Профили](Bench/HeelLab/Profiles/Variants) | 72 профиля для восьми категорий обуви и девяти конфигураций ригов |
| [HeelLab](Bench/HeelLab) | Процедурные модели, пакетный валидатор и сценарии T01–T16 |
| [Матрица T09–T11](Bench/HeelLab/Stage4/compatibility.csv) | 243 успешные комбинации при 30, 60 и 120 Гц |

На контрольных колодках подтверждены углы до 55° для Q65 и до 50° для синтетической иерархии LabB. Вариант LabB.Fixed рассчитан на жёсткую подошву без сгиба пальцев. Новому скелету нужна собственная калибровка. Подключение анимации, выбор опор и применение позы описаны в [руководстве по интеграции](docs/HHDEV-Integration.md).

Условия измерения времени и памяти приведены в [отчёте T16](docs/HHDEV-Stage4.md). Бюджет подтверждён для заранее переданных компонентов опоры. Общий поиск через мир UE в пробном замере выделял память.

## Документация и лицензия

- [Техническое задание](docs/HHDEV-Spec.md) · [PDF](docs/HHDEV-Spec.pdf) · [Исходный план](docs/HHDEV-Plan.md)
- [Методика испытаний](docs/HHDEV-TestProtocol.md) · [Результаты и ограничения версии 1.0](docs/HHDEV-Stage4.md)
- Отправной точкой послужила статья [The High Heel Problem](https://simonschreibt.de/gat/the-high-heel-problem/).

Код, документация и собственные материалы HHDEV распространяются по [лицензии MIT](LICENSE). Движок и исходные ассеты Epic в поставку не входят. Стенд использует шаблоны из локальной установки UE. Условия MIT проекта HHDEV не распространяются на ресурсы Epic и материалы по внешним ссылкам.
