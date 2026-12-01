import java.io.BufferedReader;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.lang.management.ManagementFactory;
import java.net.BindException;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Properties;

public final class ConsoleFixture {
    public static void main(String[] args) throws Exception {
        for (String arg : args) {
            if (arg.startsWith("--load-fixture-class=")) Class.forName(arg.substring("--load-fixture-class=".length()));
        }
        String expectedJava = System.getProperty("fixture.java", "1.8");
        if (!expectedJava.equals(System.getProperty("java.specification.version"))) {
            throw new IllegalStateException("Expected Java " + expectedJava);
        }
        if (java.util.Arrays.asList(args).contains("--expect-windows-libraries") &&
            !"libraries/a.jar;libraries/b.jar".equals(System.getProperty("legacyClassPath"))) {
            throw new IllegalStateException("Expected converted Windows library paths");
        }
        if (java.util.Arrays.asList(args).contains("--report-launch")) {
            System.out.println("fixture launch: " + System.getProperty("fixture.argfile") + " " + java.util.Arrays.toString(args));
        }
        if (java.util.Arrays.asList(args).contains("--report-mod-failure")) {
            System.err.println("[12:00:00] [main/ERROR] [ne.mi.fm.lo.ModSorter/LOADING]: Missing or unsupported mandatory dependencies:");
            System.err.println("\tMod ID: 'fixture_library', Requested by: 'workshop', Expected range: '[2.0,3.0)', Actual version: '[MISSING]'");
            System.err.println("[12:00:00] [main/ERROR]: ModLoadingException");
            System.exit(1);
        }
        if (java.util.Arrays.asList(args).contains("--report-quilt-failure")) {
            System.err.println("---- Quilt Loader: Failed to load ----");
            System.err.println("-- Error 1 --");
            System.err.println("Builder's Tools requires version [3.0.0, ?) of absent_library, which is missing!");
            System.err.println("---- end of report ----");
            System.exit(1);
        }
        if (args.length == 2 && "--check-properties".equals(args[0])) {
            checkProperties(args[1]);
            return;
        }
        if (java.util.Arrays.asList(args).contains("--hold-startup")) {
            BufferedReader input = new BufferedReader(new InputStreamReader(System.in, "UTF-8"));
            while (input.readLine() != null) { }
            return;
        }
        if (Files.deleteIfExists(Paths.get("fixture-bind-request"))) {
            Files.createFile(Paths.get("fixture-bind-ready"));
            long deadline = System.nanoTime() + 10_000_000_000L;
            while (!Files.exists(Paths.get("fixture-bind-release"))) {
                if (System.nanoTime() >= deadline) throw new IOException("Timed out waiting to bind the fixture port");
                Thread.sleep(25);
            }
        }
        try (ServerSocket socket = bindServer();
             BufferedReader input = new BufferedReader(new InputStreamReader(System.in, "UTF-8"))) {
            Thread status = new Thread(() -> respondToStatus(socket));
            status.setDaemon(true);
            status.start();
            Files.write(Paths.get("fixture-pid.txt"), ManagementFactory.getRuntimeMXBean().getName().split("@")[0]
                .getBytes(StandardCharsets.UTF_8));
            if (!java.util.Arrays.asList(args).contains("--quiet-ready")) {
                System.out.println("Done (0.100s)! For help, type \"help\"");
            }
            long tickOrigin = System.nanoTime();
            String line;
            while ((line = input.readLine()) != null) {
                if ("list".equals(line)) {
                    System.out.println("There are 0 of a max of 20 players online");
                }
                if ("report-heap".equals(line)) {
                    System.out.println("JVM flags: " + ManagementFactory.getRuntimeMXBean().getInputArguments());
                }
                if ("time query gametime".equals(line)) {
                    System.out.println("[12:34:56] [Server thread/INFO]: The time is " +
                        ((System.nanoTime() - tickOrigin) / 55_555_555L));
                }
                if ("console-important".equals(line)) {
                    System.out.println("[12:34:56] [Server thread/INFO]: fixture startup noise");
                    System.out.println("[12:34:56] [Server thread/INFO]: <PlayerOne> Hello");
                    System.out.println("[12:34:56] [Server thread/INFO]: PlayerOne issued server command: /list");
                    System.out.println("[12:34:56] [Server thread/INFO] [minecraft/MinecraftServer]: PlayerOne fell from a high place");
                }
                if ("console-anchors".equals(line)) {
                    System.out.println("console-anchor: before");
                    System.out.println("console-anchor: after");
                }
                if ("console-wrap".equals(line)) {
                    char[] message = new char[300];
                    java.util.Arrays.fill(message, 'x');
                    System.out.println("wrap-start " + new String(message) + " wrap-end");
                }
                if ("console-burst".equals(line)) {
                    for (int i = 0; i < 2100; i++) {
                        System.out.println("fixture log line " + i);
                    }
                    System.out.println("fixture burst complete");
                }
                if (line.startsWith("whitelist ")) {
                    if ("whitelist on".equals(line) || "whitelist off".equals(line)) {
                        Path settings = Paths.get("server.properties");
                        Properties values = new Properties();
                        try (BufferedReader reader = Files.newBufferedReader(settings, StandardCharsets.UTF_8)) {
                            values.load(reader);
                        }
                        values.setProperty("white-list", Boolean.toString("whitelist on".equals(line)));
                        try (java.io.BufferedWriter writer = Files.newBufferedWriter(settings, StandardCharsets.UTF_8)) {
                            values.store(writer, null);
                        }
                    }
                    if ("whitelist add PlayerOne".equals(line)) {
                        Files.write(Paths.get("whitelist.json"),
                            ("[{\"uuid\":\"e803b4f6-5845-4d70-89ec-d97d8266c35b\",\"name\":\"playerone\"}]")
                            .getBytes(StandardCharsets.UTF_8));
                    }
                    System.out.println("Fixture received " + line);
                }
                if (line.startsWith("gamemode ")) {
                    System.out.println("Fixture received " + line);
                }
                if ("op PlayerOne".equals(line) || "deop PlayerOne".equals(line)) {
                    Files.write(Paths.get("ops.json"), ("op PlayerOne".equals(line)
                        ? "[{\"uuid\":\"e803b4f6-5845-4d70-89ec-d97d8266c35b\",\"name\":\"PlayerOne\",\"level\":4,\"bypassesPlayerLimit\":false}]"
                        : "[]").getBytes(StandardCharsets.UTF_8));
                    System.out.println("Fixture received " + line);
                }
                if ("ban Alex".equals(line) || "pardon Alex".equals(line)) {
                    boolean ban = "ban Alex".equals(line);
                    Files.write(Paths.get("banned-players.json"), (ban
                        ? "[{\"uuid\":\"1800f370-103a-4100-978b-270cc58a1500\",\"name\":\"Alex\",\"expires\":\"forever\"}]"
                        : "[]").getBytes(StandardCharsets.UTF_8));
                    System.out.println("Fixture received " + line);
                    if (ban) System.out.println("[12:00:04] [Server thread/INFO]: Alex left the game");
                }
                if ("kick PlayerOne".equals(line)) {
                    System.out.println("Fixture received " + line);
                    System.out.println("[12:00:04] [Server thread/INFO]: PlayerOne left the game");
                }
                if ("save-all".equals(line)) {
                    System.out.println("Saved the game");
                }
                if ("report-idle-pause".equals(line)) {
                    System.out.println("[12:00:00] [Server thread/INFO]: Server empty for 2 seconds, pausing");
                }
                if ("report-player-join".equals(line)) {
                    System.out.println("[12:00:01] [Server thread/INFO]: PlayerOne joined the game");
                }
                if ("report-second-player-join".equals(line)) {
                    System.out.println("[12:00:02] [Server thread/INFO]: Alex joined the game");
                }
                if ("report-idle-chat".equals(line)) {
                    System.out.println("[12:00:02] [Server thread/INFO]: <PlayerOne> Server empty for 2 seconds, pausing");
                }
                if ("stop".equals(line)) {
                    if (java.util.Arrays.asList(args).contains("--ignore-stop")) {
                        Thread.sleep(120_000);
                    }
                    if (java.util.Arrays.asList(args).contains("--slow-stop")) {
                        Thread.sleep(2600);
                    }
                    if (java.util.Arrays.asList(args).contains("--no-save-at-stop")) {
                        return;
                    }
                    Files.createDirectories(Paths.get("world"));
                    Files.write(Paths.get("world", "saved-at-stop.txt"), "Saved by fixture".getBytes(StandardCharsets.UTF_8));
                    System.out.println("Saved the game");
                    if (java.util.Arrays.asList(args).contains("--fail-save-at-stop")) {
                        System.err.println("Failed to save chunk in fixture");
                    }
                    return;
                }
            }
            throw new IllegalStateException("Expected stop command");
        }
    }

    private static ServerSocket bindServer() throws IOException {
        try {
            return new ServerSocket(serverPort(), 10, InetAddress.getByName("127.0.0.1"));
        } catch (BindException e) {
            System.err.println("**** FAILED TO BIND TO PORT!");
            throw e;
        }
    }

    private static int serverPort() throws IOException {
        Integer override = Integer.getInteger("fixture.port");
        if (override != null) return override;
        Path path = Paths.get("server.properties");
        if (!Files.exists(path)) return 25683;
        Properties values = new Properties();
        try (BufferedReader reader = Files.newBufferedReader(path, StandardCharsets.UTF_8)) {
            values.load(reader);
        }
        return Integer.parseInt(values.getProperty("server-port", "25683").trim());
    }

    private static void checkProperties(String file) throws IOException {
        Properties values = new Properties();
        try (BufferedReader reader = Files.newBufferedReader(Paths.get(file), StandardCharsets.UTF_8)) {
            values.load(reader);
        }
        String motd = " \u041c\u0438\u0440: #2 = \ud83c\udf31 \\ \u043a\u043e\u043d\u0435\u0446 ";
        if (!motd.equals(values.getProperty("motd")) || !"25576".equals(values.getProperty("server-port"))
                || !"3".equals(values.getProperty("difficulty")) || !" leading:secret  ".equals(values.getProperty("rcon.password"))) {
            throw new IllegalStateException("Java properties did not round-trip");
        }
    }

    private static void respondToStatus(ServerSocket listener) {
        byte[] status = "{\"description\":{\"text\":\"Java fixture\"},\"players\":{\"online\":2,\"max\":20}}"
            .getBytes(StandardCharsets.UTF_8);
        while (!listener.isClosed()) {
            try (Socket socket = listener.accept()) {
                socket.setSoTimeout(1200);
                DataInputStream input = new DataInputStream(socket.getInputStream());
                int length = input.readUnsignedByte();
                if (length == 0 || length > 100) {
                    continue;
                }
                byte[] handshake = new byte[length];
                input.readFully(handshake);
                if (handshake[0] != 0 || handshake[length - 1] != 1
                    || input.readUnsignedByte() != 1 || input.readUnsignedByte() != 0) {
                    continue;
                }
                DataOutputStream output = new DataOutputStream(socket.getOutputStream());
                output.writeByte(status.length + 2);
                output.writeByte(0);
                output.writeByte(status.length);
                output.write(status);
                output.flush();
            } catch (IOException ignored) {
                // TCP-only checks and shutdown may close a connection before any packet is sent.
            }
        }
    }
}
