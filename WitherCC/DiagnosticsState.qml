import QtQuick

QtObject {
    objectName: "diagnosticsState"
    property bool emptyFixture: false
    property int detail: 1
    property int retention: 2
    property bool showCrash: true
    property var recycled: []
    readonly property var channels: ["Клиент","Сервер","Лаунчер"]
    readonly property var journal: [
        {id:"fabric",channel:0,title:"Fabric 1.21.1",when:"10 дек. · 19:42",tag:"Последний запуск", text:
            "[19:42:01] [INFO] Подготовлена тестовая сборка Fabric 1.21.1\n[19:42:02] [INFO] Java 21 · выделено 4 ГБ\n[19:42:03] [WARN] Для пакета ресурсов нет миниатюры\n[19:42:06] [INFO] Окно клиента открыто\n[19:43:09] [INFO] Сохранён тестовый мир"},
        {id:"vanilla",channel:0,title:"Vanilla 1.21.1",when:"10 дек. · 18:07",tag:"Архив", text:
            "[18:07:04] [INFO] Читаю настройки экземпляра\n[18:07:05] [ERROR] Тестовый сбой запуска: не найдена библиотека\n[18:07:05] [INFO] Код завершения: 1"},
        {id:"server",channel:1,title:"Сервер Vanilla",when:"10 дек. · 19:50",tag:"Последний запуск", text:
            "[19:50:11] [INFO] Сервер запущен\n[19:50:13] [WARN] Тестовое предупреждение об отставании\n[19:50:15] [INFO] Подготовлена резервная копия"},
        {id:"launcher",channel:2,title:"Wither",when:"10 дек. · 19:40",tag:"Текущий", text:
            "[19:40:00] [INFO] Интерфейс готов\n[19:40:06] [INFO] https://fixture.invalid/manifest\n[19:40:07] [WARN] Тестовый узел 192.0.2.44:25565\n[19:40:09] [WARN] access_token=PREVIEW-EXAMPLE\n[19:40:10] [INFO] C:\\Wither-Fixture\\logs\\demo.txt"}
    ]
    readonly property var starterShots: [
        {id:"pines",pack:"Fabric 1.21.1",filename:"2026-12-10_19.47.02.png",when:"10 дек. · 19:47",size:"2,1 МБ",art:"assets/training/pines-night.png"},
        {id:"sunset",pack:"Vanilla 1.21.1",filename:"2026-12-10_19.25.01.png",when:"10 дек. · 19:25",size:"1,8 МБ",art:"assets/training/mountains-sunset.png"},
        {id:"dunes",pack:"Fabric 1.21.1",filename:"2026-12-10_18.14.07.png",when:"10 дек. · 18:14",size:"1,6 МБ",art:"assets/training/desert-sunset.png"},
        {id:"night",pack:"Vanilla 1.21.1",filename:"2026-12-10_17.31.04.png",when:"10 дек. · 17:31",size:"2,3 МБ",art:"assets/training/desert-night.png"},
        {id:"missing",pack:"Vanilla 1.21.1",filename:"2026-12-10_15.10.06.png",when:"10 дек. · 15:10",size:"0 Б",art:""}
    ]
    property bool pagingFixture: false
    readonly property var shots: emptyFixture ? [] : starterShots.concat(pagingFixture ?
       Array.from({length:13},(_,i)=>({id:"archive"+i,pack:"Архивная сборка",filename:"archive-"+(i+1)+".png",
                       when:"9 дек. · 20:00",size:"1,8 МБ",art:starterShots[i%4].art})) : []).filter(shot=>!recycled.includes(shot.id))
    function trash(id: string) {
        if (shots.some(shot=>shot.id===id)) recycled=recycled.concat(id)
    }
}
