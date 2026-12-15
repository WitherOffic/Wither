package dev.wither.offline;

public final class WitherOfflineNameBridge {
    private static String decode(String hex) {
        if (!hex.matches("[0-9a-f]{12,64}") || (hex.length() & 3) != 0)
            throw new IllegalArgumentException("Invalid offline nickname");
        StringBuilder name = new StringBuilder(hex.length() / 4);
        for (int i = 0; i < hex.length(); i += 4)
            name.append((char) Integer.parseInt(hex.substring(i, i + 4), 16));
        String value = name.toString();
        if (!value.matches("[A-Za-z0-9_\\u0410-\\u044f\\u0401\\u0451]{3,16}"))
            throw new IllegalArgumentException("Invalid offline nickname");
        return value;
    }

    public static void main(String[] args) throws Throwable {
        if (args.length < 4) throw new IllegalArgumentException("Missing offline parameters");
        String entry = args[1];
        if (!entry.equals("net.minecraft.client.main.Main") &&
            !entry.equals("net.fabricmc.loader.impl.launch.knot.KnotClient") &&
            !entry.equals("net.fabricmc.loader.launch.knot.KnotClient") &&
            !entry.equals("org.quiltmc.loader.impl.launch.knot.KnotClient"))
            throw new IllegalArgumentException("Unsupported offline entry point");
        String[] game = java.util.Arrays.copyOfRange(args, 2, args.length);
        int name = -1;
        for (int i = 0; i + 1 < game.length; i++) {
            if (!game[i].equals("--username")) continue;
            if (name >= 0 || !game[i + 1].equals("WitherOfflinePlaceholder")) {
                throw new IllegalArgumentException("Invalid offline name parameter");
            }
            name = i + 1;
        }
        if (name < 0) throw new IllegalArgumentException("Missing offline name parameter");
        game[name] = decode(args[0]);
        try {
            Class.forName(entry, true, WitherOfflineNameBridge.class.getClassLoader()).getMethod("main", String[].class)
                .invoke(null, (Object) game);
        } catch (java.lang.reflect.InvocationTargetException failure) {
            throw failure.getCause();
        }
    }
}