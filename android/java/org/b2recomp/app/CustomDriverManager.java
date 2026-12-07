package org.b2recomp.app;

import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * Handles importing, validating, and extracting custom Vulkan GPU drivers (.so or .zip / .adpkg packages)
 * into the app's private executable files directory so Bionic dlopen() can load them under Android SELinux rules.
 */
public class CustomDriverManager {

    public static class DriverInfo {
        public boolean ok;
        public String error;
        public String displayName;
        public String author;
        public String version;
        public String description;
        public String libraryName;
        public String resolvedSoPath;
        public String driverDir;
        public String sourceLabel;
    }

    public static File getInternalDriverDir(Context ctx) {
        File dir = new File(ctx.getFilesDir(), "custom_driver");
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    public static File getExternalDriversDir() {
        File dir = new File("/sdcard/B2recomp/drivers");
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    public static void clearInternalDriverDir(Context ctx) {
        File dir = getInternalDriverDir(ctx);
        File[] files = dir.listFiles();
        if (files != null) {
            for (File f : files) {
                if (f.isDirectory()) deleteRecursive(f);
                else f.delete();
            }
        }
    }

    private static void deleteRecursive(File f) {
        if (f.isDirectory()) {
            File[] children = f.listFiles();
            if (children != null) {
                for (File c : children) deleteRecursive(c);
            }
        }
        f.delete();
    }

    public static String queryUriFileName(Context ctx, Uri uri) {
        String result = null;
        if ("content".equals(uri.getScheme())) {
            try (Cursor cursor = ctx.getContentResolver().query(uri, null, null, null, null)) {
                if (cursor != null && cursor.moveToFirst()) {
                    int idx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                    if (idx >= 0) result = cursor.getString(idx);
                }
            } catch (Exception ignored) {
            }
        }
        if (result == null) {
            result = uri.getLastPathSegment();
            if (result != null) {
                int slash = result.lastIndexOf('/');
                if (slash >= 0) result = result.substring(slash + 1);
            }
        }
        return result != null && !result.isEmpty() ? result : "custom_driver.so";
    }

    public static List<File> scanAvailableDriverFiles() {
        List<File> out = new ArrayList<>();
        File[] roots = new File[] {
            getExternalDriversDir(),
            new File("/sdcard/B2recomp"),
            new File("/sdcard/Download")
        };
        for (File root : roots) {
            if (root == null || !root.exists() || !root.isDirectory()) continue;
            File[] list = root.listFiles();
            if (list == null) continue;
            for (File f : list) {
                if (!f.isFile()) continue;
                String low = f.getName().toLowerCase();
                if (low.endsWith(".so") || low.endsWith(".zip") || low.endsWith(".adpkg")) {
                    boolean dup = false;
                    for (File existing : out) {
                        if (existing.getAbsolutePath().equals(f.getAbsolutePath())) {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup) out.add(f);
                }
            }
        }
        return out;
    }

    public static DriverInfo installFromUri(Context ctx, Uri uri) {
        String name = queryUriFileName(ctx, uri);
        try {
            File cacheCopy = new File(getExternalDriversDir(), sanitizeFileName(name));
            try (InputStream in = ctx.getContentResolver().openInputStream(uri);
                 FileOutputStream out = new FileOutputStream(cacheCopy)) {
                if (in == null) {
                    DriverInfo info = new DriverInfo();
                    info.ok = false;
                    info.error = "Unable to open selected file stream";
                    return info;
                }
                byte[] buf = new byte[65536];
                int n;
                while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            }
            return installFromFile(ctx, cacheCopy);
        } catch (Exception e) {
            try (InputStream in = ctx.getContentResolver().openInputStream(uri)) {
                if (in == null) {
                    DriverInfo info = new DriverInfo();
                    info.ok = false;
                    info.error = "Unable to read URI: " + e.getMessage();
                    return info;
                }
                return installFromStream(ctx, in, name, name);
            } catch (Exception ex) {
                DriverInfo info = new DriverInfo();
                info.ok = false;
                info.error = "Failed to load driver: " + ex.getMessage();
                return info;
            }
        }
    }

    public static DriverInfo installFromFile(Context ctx, File file) {
        if (file == null || !file.exists() || !file.isFile()) {
            DriverInfo info = new DriverInfo();
            info.ok = false;
            info.error = "File does not exist";
            return info;
        }
        try (FileInputStream in = new FileInputStream(file)) {
            return installFromStream(ctx, in, file.getName(), file.getAbsolutePath());
        } catch (Exception e) {
            DriverInfo info = new DriverInfo();
            info.ok = false;
            info.error = "Failed to read file: " + e.getMessage();
            return info;
        }
    }

    private static DriverInfo installFromStream(Context ctx, InputStream in, String fileName, String sourceLabel) throws Exception {
        DriverInfo info = new DriverInfo();
        info.sourceLabel = sourceLabel;
        File dstDir = getInternalDriverDir(ctx);
        clearInternalDriverDir(ctx);

        String low = fileName.toLowerCase();
        if (low.endsWith(".zip") || low.endsWith(".adpkg")) {
            String metaJson = null;
            List<File> extractedSoFiles = new ArrayList<>();
            try (ZipInputStream zis = new ZipInputStream(in)) {
                ZipEntry entry;
                byte[] buf = new byte[65536];
                while ((entry = zis.getNextEntry()) != null) {
                    if (entry.isDirectory()) continue;
                    String entryName = new File(entry.getName()).getName();
                    if (entryName.isEmpty()) continue;
                    if (entryName.equalsIgnoreCase("meta.json")) {
                        ByteArrayOutputStream bos = new ByteArrayOutputStream();
                        int n;
                        while ((n = zis.read(buf)) > 0) bos.write(buf, 0, n);
                        metaJson = new String(bos.toByteArray(), StandardCharsets.UTF_8);
                    } else if (entryName.toLowerCase().endsWith(".so") || entryName.toLowerCase().contains(".so.")) {
                        File outSo = new File(dstDir, sanitizeFileName(entryName));
                        try (FileOutputStream fos = new FileOutputStream(outSo)) {
                            int n;
                            while ((n = zis.read(buf)) > 0) fos.write(buf, 0, n);
                        }
                        makeExecutable(outSo);
                        extractedSoFiles.add(outSo);
                    }
                    zis.closeEntry();
                }
            }

            if (extractedSoFiles.isEmpty()) {
                info.ok = false;
                info.error = "No .so shared libraries found inside archive " + fileName;
                return info;
            }

            info.displayName = fileName;
            info.version = "Custom Package";
            info.description = extractedSoFiles.size() + " library file(s)";
            if (metaJson != null) {
                try {
                    JSONObject obj = new JSONObject(metaJson);
                    info.displayName = obj.optString("name", fileName);
                    info.author = obj.optString("author", "");
                    info.version = obj.optString("driverVersion", obj.optString("version", "Custom"));
                    info.description = obj.optString("description", info.description);
                    info.libraryName = obj.optString("libraryName", "");
                } catch (Exception ignored) {
                }
            }

            File primarySo = null;
            if (info.libraryName != null && !info.libraryName.isEmpty()) {
                for (File f : extractedSoFiles) {
                    if (f.getName().equalsIgnoreCase(info.libraryName)) {
                        primarySo = f;
                        break;
                    }
                }
            }
            if (primarySo == null) {
                for (File f : extractedSoFiles) {
                    String fn = f.getName().toLowerCase();
                    if (fn.contains("vulkan") || fn.contains("turnip") || fn.contains("freedreno") || fn.contains("panfrost") || fn.contains("mali")) {
                        primarySo = f;
                        break;
                    }
                }
            }
            if (primarySo == null) {
                primarySo = extractedSoFiles.get(0);
            }

            String elfErr = validateArm64Elf(primarySo);
            if (elfErr != null) {
                info.ok = false;
                info.error = elfErr;
                return info;
            }

            info.ok = true;
            info.libraryName = primarySo.getName();
            info.resolvedSoPath = primarySo.getAbsolutePath();
            info.driverDir = dstDir.getAbsolutePath();
            return info;
        } else {
            String cleanName = sanitizeFileName(fileName);
            if (!cleanName.toLowerCase().endsWith(".so")) cleanName += ".so";
            File outSo = new File(dstDir, cleanName);
            try (FileOutputStream fos = new FileOutputStream(outSo)) {
                byte[] buf = new byte[65536];
                int n;
                while ((n = in.read(buf)) > 0) fos.write(buf, 0, n);
            }
            makeExecutable(outSo);

            String elfErr = validateArm64Elf(outSo);
            if (elfErr != null) {
                outSo.delete();
                info.ok = false;
                info.error = elfErr;
                return info;
            }

            info.ok = true;
            info.displayName = fileName;
            info.version = String.format("%.2f MB", outSo.length() / (1024.0 * 1024.0));
            info.description = "Standalone ARM64 Vulkan shared library";
            info.libraryName = outSo.getName();
            info.resolvedSoPath = outSo.getAbsolutePath();
            info.driverDir = dstDir.getAbsolutePath();
            return info;
        }
    }

    private static void makeExecutable(File f) {
        try {
            f.setReadable(true, false);
            f.setWritable(true, true);
            f.setExecutable(true, false);
        } catch (Exception ignored) {
        }
    }

    public static String validateArm64Elf(File f) {
        if (f == null || !f.exists() || f.length() < 64) {
            return "File is empty or too small to be a valid ELF shared library";
        }
        byte[] hdr = new byte[20];
        try (FileInputStream fis = new FileInputStream(f)) {
            if (fis.read(hdr) < 20) return "Could not read ELF header";
        } catch (Exception e) {
            return "Read error: " + e.getMessage();
        }
        if (hdr[0] != 0x7f || hdr[1] != 'E' || hdr[2] != 'L' || hdr[3] != 'F') {
            return "Not a valid ELF shared library (.so) or ZIP driver package";
        }
        if (hdr[4] != 2) {
            return "32-bit ELF library detected; 64-bit (arm64-v8a) Vulkan driver required";
        }
        int eMachine = (hdr[18] & 0xff) | ((hdr[19] & 0xff) << 8);
        if (eMachine != 183) { /* EM_AARCH64 = 183 */
            return "ELF architecture mismatch (e_machine=" + eMachine + ", expected ARM64=183)";
        }
        return null;
    }

    private static String sanitizeFileName(String s) {
        return s.replaceAll("[^a-zA-Z0-9._-]", "_");
    }
}
