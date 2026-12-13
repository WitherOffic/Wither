#pragma once
namespace UpdateProfileProbe {
inline bool ready(QQuickWindow *window,Library &library,const QVariantMap &settings,ScreenshotGallery *gallery) {
    if(!window || window->property("currentTheme").toInt()!=3 || !window->property("guideSeen").toBool() ||
       settings.value("memory").toString()!="6" || settings.value("timer").toBool() ||
       settings.value("winter").toBool() || !settings.value("dnd").toBool() || library.total()!=2 || !gallery) return false;
    auto *account=window->property("profileAccountState").value<QObject*>();
    if(!account || !account->property("offline").toBool() || account->property("nickname").toString()!="LabBuilder") return false;
    int primary=0,secondary=0;
    for(int row=0;row<library.rowCount();++row) {
        const auto i=library.index(row,0);
        const auto id=library.data(i,Library::PackId).toString();
        if(id=="50000000-0000-4000-8000-000000000001" &&
           library.data(i,Library::Name).toString()==QStringLiteral("Зимняя сборка") &&
           library.data(i,Library::Minecraft).toString()=="1.20.1" &&
           library.data(i,Library::Memory).toInt()==6144) ++primary;
        if(id=="50000000-0000-4000-8000-000000000002" &&
           library.data(i,Library::Name).toString()=="Unmodified survival") ++secondary;
    }
    const auto worlds=library.scanPackContent("50000000-0000-4000-8000-000000000001",4).value("rows").toList();
    if(primary!=1 || secondary!=1 || worlds.size()!=1) return false;
    QEventLoop loop;
    QObject::connect(gallery,&ScreenshotGallery::changed,&loop,[&] {if(!gallery->busy()) loop.quit();});
    if(!gallery->refresh()) return false;
    QTimer::singleShot(4000,&loop,&QEventLoop::quit);
    if(gallery->busy()) loop.exec();
    const auto shots=gallery->shots();
    return !gallery->busy() && shots.size()==1 && shots.front().toMap().value("filename").toString()=="before-update.png" &&
        shots.front().toMap().value("packId").toString()=="50000000-0000-4000-8000-000000000001";
}
}
