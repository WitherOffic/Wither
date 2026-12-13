package fixture;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;

public final class VanillaLaunchProbe {
    public static void main(String[] args) throws Exception {
        if (args.length != 6 || !args[0].equals("--gameDir") ||
            !Files.isSameFile(Path.of(args[1]), Path.of(".")) ||
            !args[2].equals("--accessToken") || !args[3].equals("${auth_access_token}") ||
            !args[4].equals("--versionType") ||
            !args[5].equals(System.getenv("WITHER_TEST_EXPECTED_VERSION")) ||
            Arrays.asList(args).contains("--demo") ||
            !Files.isDirectory(Path.of(System.getProperty("java.library.path"))) ||
            System.getenv("JAVA_TOOL_OPTIONS") != null) {
            System.exit(22);
        }
        System.out.println("Java launch fixture: classpath, arguments and working directory verified.");
    }
}