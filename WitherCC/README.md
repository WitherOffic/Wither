# Wither

Новая отдельная рабочая папка для C++ / Qt Quick. Цель: заново написать реализацию, сохранив дизайн, интерфейс, поведение, данные и существующий API Wither. Первый рабочий экран реализован на C++ и Qt Quick.

1. [Эталон и разница между GitHub и Windows-сборкой](docs/00-reference.md)
2. [Окно, темы и навигация](docs/01-shell-themes.md)
3. [Библиотека, настройки и бэкапы](docs/02-library-settings-backups.md)
4. [Каталоги, импорт и загрузки](docs/03-catalog-downloads.md)
5. [Запуск игры и локальная сессия](docs/04-game-runtime.md)
6. [Аккаунты, вход и скины](docs/05-accounts-skins.md)
7. [Друзья, прогресс и косметика](docs/06-social-profiles.md)
8. [Minecraft-серверы и конфигурация](docs/07-server-runtime.md)
9. [Обучение, анимации и ресурсы](docs/08-onboarding-motion.md)
10. [Установка, обновления и платформы](docs/09-distribution-platforms.md)
11. [Порядок работ и правила проверки](docs/10-acceptance.md)

В `evidence/` лежат снимки структуры: хэши файлов и индексы XAML. Первый статус и следующая задача — в [STATUS.md](STATUS.md).

[Критерии производительности и план замеров](docs/11-performance.md)

[Первый рабочий блок: сборка и ограничения](docs/12-first-implementation.md)


[Матрица переноса интерфейса](docs/13-ui-parity.md)

Для сборки нужны Qt 6.8+ и заголовки/библиотека zlib. Windows-скрипт подхватывает zlib, поставляемую с локальным MinGW SDK, при её наличии.

Публикация: Release-Wither.cmd. Подробности и имена пакетов: [выпуск Wither](docs/26-release-cadence.md).
