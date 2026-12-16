#pragma once
#include <QList>
#include <QString>

namespace ClassicForgeProfile {
struct LibraryPin { QString coordinate, path, sha256, source; qint64 size; };
// Full runtime dependency lists from pinned installers; SHA-256 verified against
// library metadata SHA-1 or directly against the verified installer entry.
inline QList<LibraryPin> librariesFor(const QString &game,const QString &build) {
    if(game=="1.7.10" && build=="10.13.4.1614-1.7.10") return {
        {"net.minecraftforge:forge:1.7.10-10.13.4.1614-1.7.10","net/minecraftforge/forge/1.7.10-10.13.4.1614-1.7.10/forge-1.7.10-10.13.4.1614-1.7.10.jar","00d1ca02192c7efb87da95552ebf247021f1e1d642f86d0a03076314def11529","",3018833},
        {"net.minecraft:launchwrapper:1.12","net/minecraft/launchwrapper/1.12/launchwrapper-1.12.jar","57f402b626d16cc2705bf2a37add7adbb074f0ca3b3102fa6e23aa303dae682f","https://libraries.minecraft.net/net/minecraft/launchwrapper/1.12/launchwrapper-1.12.jar",32999},
        {"org.ow2.asm:asm-all:5.0.3","org/ow2/asm/asm-all/5.0.3/asm-all-5.0.3.jar","09d44e6adddaab9fd89ea3164c439f71c755769fa8d3a940352ab3d2003b98ff","https://libraries.minecraft.net/org/ow2/asm/asm-all/5.0.3/asm-all-5.0.3.jar",241639},
        {"com.typesafe.akka:akka-actor_2.11:2.3.3","com/typesafe/akka/akka-actor_2.11/2.3.3/akka-actor_2.11-2.3.3.jar","4ccbc821a417f0174c9734fc721f078177cacef94ded09c3775ebf40c6a7bdfd","https://maven.minecraftforge.net/com/typesafe/akka/akka-actor_2.11/2.3.3/akka-actor_2.11-2.3.3.jar",2514991},
        {"com.typesafe:config:1.2.1","com/typesafe/config/1.2.1/config-1.2.1.jar","c160fbd78f51a0c2375a794e435ce2112524a6871f64d0331895e9e26ee8b9ee","https://maven.minecraftforge.net/com/typesafe/config/1.2.1/config-1.2.1.jar",219554},
        {"org.scala-lang:scala-actors-migration_2.11:1.1.0","org/scala-lang/scala-actors-migration_2.11/1.1.0/scala-actors-migration_2.11-1.1.0.jar","b89d0beb76df20c7b2c2bee59ba53b802cc48566bc3e89ac96ce6361c5c2ee38","https://maven.minecraftforge.net/org/scala-lang/scala-actors-migration_2.11/1.1.0/scala-actors-migration_2.11-1.1.0.jar",58018},
        {"org.scala-lang:scala-compiler:2.11.1","org/scala-lang/scala-compiler/2.11.1/scala-compiler-2.11.1.jar","3aa616f5c56d2052fc5e3231f3e8cf1736f876caff0142a66096fc5b4dc87ae5","https://maven.minecraftforge.net/org/scala-lang/scala-compiler/2.11.1/scala-compiler-2.11.1.jar",13449765},
        {"org.scala-lang.plugins:scala-continuations-library_2.11:1.0.2","org/scala-lang/plugins/scala-continuations-library_2.11/1.0.2/scala-continuations-library_2.11-1.0.2.jar","8dd0a4941f4564117cc991734ca36aa53dff6bb0be329f39eab46d8819f60d1a","https://maven.minecraftforge.net/org/scala-lang/plugins/scala-continuations-library_2.11/1.0.2/scala-continuations-library_2.11-1.0.2.jar",25365},
        {"org.scala-lang.plugins:scala-continuations-plugin_2.11.1:1.0.2","org/scala-lang/plugins/scala-continuations-plugin_2.11.1/1.0.2/scala-continuations-plugin_2.11.1-1.0.2.jar","79329971a31ede7b6823f21a6ab765506b4093d9276debdc9dbe17b996884f2b","https://maven.minecraftforge.net/org/scala-lang/plugins/scala-continuations-plugin_2.11.1/1.0.2/scala-continuations-plugin_2.11.1-1.0.2.jar",206575},
        {"org.scala-lang:scala-library:2.11.1","org/scala-lang/scala-library/2.11.1/scala-library-2.11.1.jar","088bcb80f71b6e6a2a31d2fe7288c1fd64f19663ce281b924cdfab3fb105f4f3","https://maven.minecraftforge.net/org/scala-lang/scala-library/2.11.1/scala-library-2.11.1.jar",5538130},
        {"org.scala-lang:scala-parser-combinators_2.11:1.0.1","org/scala-lang/scala-parser-combinators_2.11/1.0.1/scala-parser-combinators_2.11-1.0.1.jar","19495ce701fd9ba3c499c137e3ad5364acee8f87a01ef99e912f995a23fd4cb1","https://maven.minecraftforge.net/org/scala-lang/scala-parser-combinators_2.11/1.0.1/scala-parser-combinators_2.11-1.0.1.jar",419701},
        {"org.scala-lang:scala-reflect:2.11.1","org/scala-lang/scala-reflect/2.11.1/scala-reflect-2.11.1.jar","41938d1e89670979dd783102777a8b879999f4fb00a5b811b51c105b02a9d4f8","https://maven.minecraftforge.net/org/scala-lang/scala-reflect/2.11.1/scala-reflect-2.11.1.jar",4372892},
        {"org.scala-lang:scala-swing_2.11:1.0.1","org/scala-lang/scala-swing_2.11/1.0.1/scala-swing_2.11-1.0.1.jar","4a7c757d4d87dd37382bd777ad611b5875748aef148277cf25bb39eebb496d07","https://maven.minecraftforge.net/org/scala-lang/scala-swing_2.11/1.0.1/scala-swing_2.11-1.0.1.jar",726500},
        {"org.scala-lang:scala-xml_2.11:1.0.2","org/scala-lang/scala-xml_2.11/1.0.2/scala-xml_2.11-1.0.2.jar","6c3338a4062c13dc2ce61630d9854d361a81656a4050e5080302f500dd4a8832","https://maven.minecraftforge.net/org/scala-lang/scala-xml_2.11/1.0.2/scala-xml_2.11-1.0.2.jar",648679},
        {"lzma:lzma:0.0.1","lzma/lzma/0.0.1/lzma-0.0.1.jar","0c3085cb93c3ef95d731c274b6f2dd195aa0405fe9328d69cab7f5e899d5e124","https://libraries.minecraft.net/lzma/lzma/0.0.1/lzma-0.0.1.jar",5762},
        {"net.sf.jopt-simple:jopt-simple:4.5","net/sf/jopt-simple/jopt-simple/4.5/jopt-simple-4.5.jar","64335a48be6b142a7d0c13ec5c82a707857aa58c0234e6eda3eaca0e96eea51b","https://libraries.minecraft.net/net/sf/jopt-simple/jopt-simple/4.5/jopt-simple-4.5.jar",61311},
        {"com.google.guava:guava:17.0","com/google/guava/guava/17.0/guava-17.0.jar","8c36a80ea613d0b6b8040a17cf837c5bbe3677bc1b06a058a6c174fdb787ebbc","https://libraries.minecraft.net/com/google/guava/guava/17.0/guava-17.0.jar",2243036},
        {"org.apache.commons:commons-lang3:3.3.2","org/apache/commons/commons-lang3/3.3.2/commons-lang3-3.3.2.jar","6b81d10754dadf184d386011486e6509c2cc0c3d33565ced4fb4402b9413d47d","https://libraries.minecraft.net/org/apache/commons/commons-lang3/3.3.2/commons-lang3-3.3.2.jar",412739},
    };
    if(game=="1.12.2" && (build=="14.23.5.2859" || build=="14.23.5.2860")) {
        QList<LibraryPin> rows{
        {"net.minecraftforge:forge:1.12.2-14.23.5.2859","net/minecraftforge/forge/1.12.2-14.23.5.2859/forge-1.12.2-14.23.5.2859.jar","bd8314729d787e35164476d75afb337afb9783917e4f6fa1f77f049adba22f2d","",4466108},
        {"org.ow2.asm:asm-debug-all:5.2","org/ow2/asm/asm-debug-all/5.2/asm-debug-all-5.2.jar","254b82bec9da4f8efbc8b1f93ab2b87f7465227a82b36cf3d05d9e77a0e8dd2e","https://maven.minecraftforge.net/org/ow2/asm/asm-debug-all/5.2/asm-debug-all-5.2.jar",387903},
        {"net.minecraft:launchwrapper:1.12","net/minecraft/launchwrapper/1.12/launchwrapper-1.12.jar","57f402b626d16cc2705bf2a37add7adbb074f0ca3b3102fa6e23aa303dae682f","https://libraries.minecraft.net/net/minecraft/launchwrapper/1.12/launchwrapper-1.12.jar",32999},
        {"org.jline:jline:3.5.1","org/jline/jline/3.5.1/jline-3.5.1.jar","7285f4a93d4205674e328a3e28e4d7cec10429f3ab5a0d7024b85746e958aeda","https://maven.minecraftforge.net/org/jline/jline/3.5.1/jline-3.5.1.jar",614590},
        {"com.typesafe.akka:akka-actor_2.11:2.3.3","com/typesafe/akka/akka-actor_2.11/2.3.3/akka-actor_2.11-2.3.3.jar","4ccbc821a417f0174c9734fc721f078177cacef94ded09c3775ebf40c6a7bdfd","https://maven.minecraftforge.net/com/typesafe/akka/akka-actor_2.11/2.3.3/akka-actor_2.11-2.3.3.jar",2514991},
        {"com.typesafe:config:1.2.1","com/typesafe/config/1.2.1/config-1.2.1.jar","c160fbd78f51a0c2375a794e435ce2112524a6871f64d0331895e9e26ee8b9ee","https://maven.minecraftforge.net/com/typesafe/config/1.2.1/config-1.2.1.jar",219554},
        {"org.scala-lang:scala-actors-migration_2.11:1.1.0","org/scala-lang/scala-actors-migration_2.11/1.1.0/scala-actors-migration_2.11-1.1.0.jar","b89d0beb76df20c7b2c2bee59ba53b802cc48566bc3e89ac96ce6361c5c2ee38","https://maven.minecraftforge.net/org/scala-lang/scala-actors-migration_2.11/1.1.0/scala-actors-migration_2.11-1.1.0.jar",58018},
        {"org.scala-lang:scala-compiler:2.11.1","org/scala-lang/scala-compiler/2.11.1/scala-compiler-2.11.1.jar","3aa616f5c56d2052fc5e3231f3e8cf1736f876caff0142a66096fc5b4dc87ae5","https://maven.minecraftforge.net/org/scala-lang/scala-compiler/2.11.1/scala-compiler-2.11.1.jar",13449765},
        {"org.scala-lang.plugins:scala-continuations-library_2.11:1.0.2_mc","org/scala-lang/plugins/scala-continuations-library_2.11/1.0.2_mc/scala-continuations-library_2.11-1.0.2_mc.jar","8dd0a4941f4564117cc991734ca36aa53dff6bb0be329f39eab46d8819f60d1a","https://maven.minecraftforge.net/org/scala-lang/plugins/scala-continuations-library_2.11/1.0.2_mc/scala-continuations-library_2.11-1.0.2_mc.jar",25365},
        {"org.scala-lang.plugins:scala-continuations-plugin_2.11.1:1.0.2_mc","org/scala-lang/plugins/scala-continuations-plugin_2.11.1/1.0.2_mc/scala-continuations-plugin_2.11.1-1.0.2_mc.jar","79329971a31ede7b6823f21a6ab765506b4093d9276debdc9dbe17b996884f2b","https://maven.minecraftforge.net/org/scala-lang/plugins/scala-continuations-plugin_2.11.1/1.0.2_mc/scala-continuations-plugin_2.11.1-1.0.2_mc.jar",206575},
        {"org.scala-lang:scala-library:2.11.1","org/scala-lang/scala-library/2.11.1/scala-library-2.11.1.jar","088bcb80f71b6e6a2a31d2fe7288c1fd64f19663ce281b924cdfab3fb105f4f3","https://maven.minecraftforge.net/org/scala-lang/scala-library/2.11.1/scala-library-2.11.1.jar",5538130},
        {"org.scala-lang:scala-parser-combinators_2.11:1.0.1","org/scala-lang/scala-parser-combinators_2.11/1.0.1/scala-parser-combinators_2.11-1.0.1.jar","19495ce701fd9ba3c499c137e3ad5364acee8f87a01ef99e912f995a23fd4cb1","https://maven.minecraftforge.net/org/scala-lang/scala-parser-combinators_2.11/1.0.1/scala-parser-combinators_2.11-1.0.1.jar",419701},
        {"org.scala-lang:scala-reflect:2.11.1","org/scala-lang/scala-reflect/2.11.1/scala-reflect-2.11.1.jar","41938d1e89670979dd783102777a8b879999f4fb00a5b811b51c105b02a9d4f8","https://maven.minecraftforge.net/org/scala-lang/scala-reflect/2.11.1/scala-reflect-2.11.1.jar",4372892},
        {"org.scala-lang:scala-swing_2.11:1.0.1","org/scala-lang/scala-swing_2.11/1.0.1/scala-swing_2.11-1.0.1.jar","4a7c757d4d87dd37382bd777ad611b5875748aef148277cf25bb39eebb496d07","https://maven.minecraftforge.net/org/scala-lang/scala-swing_2.11/1.0.1/scala-swing_2.11-1.0.1.jar",726500},
        {"org.scala-lang:scala-xml_2.11:1.0.2","org/scala-lang/scala-xml_2.11/1.0.2/scala-xml_2.11-1.0.2.jar","6c3338a4062c13dc2ce61630d9854d361a81656a4050e5080302f500dd4a8832","https://maven.minecraftforge.net/org/scala-lang/scala-xml_2.11/1.0.2/scala-xml_2.11-1.0.2.jar",648679},
        {"lzma:lzma:0.0.1","lzma/lzma/0.0.1/lzma-0.0.1.jar","0c3085cb93c3ef95d731c274b6f2dd195aa0405fe9328d69cab7f5e899d5e124","https://libraries.minecraft.net/lzma/lzma/0.0.1/lzma-0.0.1.jar",5762},
        {"java3d:vecmath:1.5.2","java3d/vecmath/1.5.2/vecmath-1.5.2.jar","09adf7955baa6bddf57a4bdbf9a91cf690261314969b59a18085ece1e05eccf9","https://libraries.minecraft.net/java3d/vecmath/1.5.2/vecmath-1.5.2.jar",318956},
        {"net.sf.trove4j:trove4j:3.0.3","net/sf/trove4j/trove4j/3.0.3/trove4j-3.0.3.jar","3c8616203d61a12a7e3487e8b34f3c198c2b5ba9e90da0c7ea32d99cd4958012","https://libraries.minecraft.net/net/sf/trove4j/trove4j/3.0.3/trove4j-3.0.3.jar",2523218},
        {"org.apache.maven:maven-artifact:3.5.3","org/apache/maven/maven-artifact/3.5.3/maven-artifact-3.5.3.jar","30d066e27379a51c8d9c67b1ab0b7e55d930c9721161b07ef1666ab9fc24c629","https://maven.minecraftforge.net/org/apache/maven/maven-artifact/3.5.3/maven-artifact-3.5.3.jar",54961},
        {"net.sf.jopt-simple:jopt-simple:5.0.3","net/sf/jopt-simple/jopt-simple/5.0.3/jopt-simple-5.0.3.jar","6f45c00908265947c39221035250024f2caec9a15c1c8cf553ebeecee289f342","https://libraries.minecraft.net/net/sf/jopt-simple/jopt-simple/5.0.3/jopt-simple-5.0.3.jar",78175},
        {"org.apache.logging.log4j:log4j-api:2.15.0","org/apache/logging/log4j/log4j-api/2.15.0/log4j-api-2.15.0.jar","c8c33e7e8e05496dae69cf0caac8c3092cffd937a164526e92922d2d566d0a55","https://maven.minecraftforge.net/org/apache/logging/log4j/log4j-api/2.15.0/log4j-api-2.15.0.jar",301804},
        {"org.apache.logging.log4j:log4j-core:2.15.0","org/apache/logging/log4j/log4j-core/2.15.0/log4j-core-2.15.0.jar","419a8512895971b7b4f4f33e620d361254e5c9552b904b0474b09ddd4a6a220b","https://maven.minecraftforge.net/org/apache/logging/log4j/log4j-core/2.15.0/log4j-core-2.15.0.jar",1789769},
        {"org.apache.logging.log4j:log4j-slf4j18-impl:2.15.0","org/apache/logging/log4j/log4j-slf4j18-impl/2.15.0/log4j-slf4j18-impl-2.15.0.jar","59fe1bae704100690335039688ce1edcd483201ba84d3cfeded1d49c155b8862","https://maven.minecraftforge.net/org/apache/logging/log4j/log4j-slf4j18-impl/2.15.0/log4j-slf4j18-impl-2.15.0.jar",21223},
        };
        if(build=="14.23.5.2860") {
            // Official 2860 retains all 21 middle libraries and drops only SLF4J 1.8 binding.
            rows[0]={"net.minecraftforge:forge:1.12.2-14.23.5.2860",
                "net/minecraftforge/forge/1.12.2-14.23.5.2860/forge-1.12.2-14.23.5.2860.jar",
                "cd3fbf85d7ca744507fd6a37a41b90122d43e616a4f8962332b1b658655e8a64","",4466148};
            rows.removeLast();
        }
        return rows;
    }
    return {};
}
}
