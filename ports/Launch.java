// SPDX-License-Identifier: GPL-2.0-only
package aster;

import java.io.File;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;

/** Resolve entry points in the bytecode that Janino actually produced.
 * Discovery runs in the guest, with no Java class parsing in kernel space. */
public final class Launch {
    private static Method entry;
    private static int matches;

    private static void scan(File dir, String prefix, int depth) throws Exception {
        if (depth > 24) throw new IllegalArgumentException("Too many package levels");
        File[] files = dir.listFiles();
        if (files == null) return;
        for (File f : files) {
            String name = f.getName();
            if (f.isDirectory()) {
                scan(f, prefix + name + ".", depth + 1);
            } else if (name.endsWith(".class") && name.indexOf('$') < 0) {
                String binaryName = prefix + name.substring(0, name.length() - 6);
                Class<?> type = Class.forName(binaryName, false, Launch.class.getClassLoader());
                try {
                    Method method = type.getDeclaredMethod("main", String[].class);
                    int flags = method.getModifiers();
                    if (Modifier.isStatic(flags) && Modifier.isPublic(flags)
                            && method.getReturnType() == Void.TYPE) {
                        entry = method;
                        matches++;
                    }
                } catch (NoSuchMethodException helperClass) {
                    // Other top-level classes can contain application logic.
                }
            }
        }
    }

    public static void main(String[] args) throws Throwable {
        scan(new File("/work"), "", 0);
        if (matches != 1) {
            System.err.println("Expected one public static void main(String[] args). Found " + matches);
            System.exit(1);
            return;
        }
        try {
            entry.setAccessible(true); // Public main on a package-private top-level class.
            entry.invoke(null, (Object) args);
        } catch (InvocationTargetException e) {
            throw e.getTargetException();
        }
    }
}
