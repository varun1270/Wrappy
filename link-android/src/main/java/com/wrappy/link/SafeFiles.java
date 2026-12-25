package com.wrappy.link;

import java.io.EOFException;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.file.AtomicMoveNotSupportedException;
import java.nio.file.FileVisitResult;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.SimpleFileVisitor;
import java.nio.file.StandardCopyOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.Arrays;
import java.util.UUID;

/** The names and the paths given by the other device must not escape their folder. */
final class SafeFiles {
    private SafeFiles() {
    }

    static String name(String name) {
        String safe = name.substring(name.replace('\\', '/').lastIndexOf('/') + 1)
                .replaceAll("[\\p{Cntrl}:*?\"<>|]", "_").trim();
        while (safe.startsWith(".")) {
            safe = safe.substring(1);
        }
        if (safe.isEmpty()) {
            return "File";
        }
        if (safe.length() > 120) { // keep the extension
            safe = safe.substring(0, 80) + safe.substring(safe.length() - 40);
        }
        return safe;
    }

    static File resolve(File root, String path) throws IOException {
        File file = new File(root, path).getCanonicalFile();
        if (!file.equals(root) && !file.getPath().startsWith(root.getPath() + File.separator)) {
            throw new IOException("This path is not allowed");
        }
        return file;
    }

    /** "name.txt", "name (2).txt"... A folder has no extension. */
    private static String numbered(String name, int number, boolean folder) {
        if (number == 1) {
            return name;
        }
        int dot = folder ? -1 : name.lastIndexOf('.');
        return dot <= 0 ? name + " (" + number + ")"
                : name.substring(0, dot) + " (" + number + ")" + name.substring(dot);
    }

    /** Create an empty file or folder, with another name if this one exists. */
    static File create(File parent, String name, boolean folder) throws IOException {
        for (int number = 1; ; ++number) {
            File file = new File(parent, numbered(name, number, folder));
            if (folder ? file.mkdir() : file.createNewFile()) {
                return file;
            }
            if (!file.exists()) {
                throw new IOException("Could not write in this folder");
            }
        }
    }

    /** A hidden file, for what is not complete yet. */
    static File partial(File parent) {
        return new File(parent, ".wrappy-" + UUID.randomUUID() + ".part");
    }

    /** Remove what remains in this folder if the phone was turned off during a transfer. */
    static void removeOldPartials(File parent, long before) {
        File[] files = parent.listFiles((folder, name) -> name.matches("\\.wrappy-[0-9a-f-]{36}\\.part"));
        for (File file : files == null ? new File[0] : files) {
            if (file.isFile() && file.lastModified() < before) {
                file.delete();
            }
        }
    }

    /** Rename without ever replacing something else. Return the new file. */
    static File place(File source, File parent, String name) throws IOException {
        if (source.isDirectory()) {
            // renaming a folder never replaces a file or a folder which is not empty
            for (int number = 1; ; ++number) {
                File target = new File(parent, numbered(name, number, true));
                if (!target.exists()) {
                    Files.move(source.toPath(), target.toPath(), StandardCopyOption.ATOMIC_MOVE);
                    return target;
                }
            }
        }
        // the rename replaces the empty file, which nobody else could create
        File target = create(parent, name, false);
        try {
            Files.move(source.toPath(), target.toPath(), StandardCopyOption.ATOMIC_MOVE);
            return target;
        } catch (IOException | RuntimeException e) {
            if (target.length() == 0) {
                target.delete();
            }
            throw e;
        }
    }

    /** Move a file or a folder into another folder. The original is only removed once it is there. */
    static File move(File source, File parent) throws IOException {
        if (!source.exists()) {
            throw new IOException("It does not exist anymore");
        }
        if (!parent.isDirectory()) {
            throw new IOException("This folder does not exist anymore");
        }
        if (parent.equals(source) || parent.getPath().startsWith(source.getPath() + File.separator)) {
            throw new IOException("A folder can not be moved into itself");
        }
        if (parent.equals(source.getParentFile())) {
            throw new IOException("It is already in this folder");
        }
        try {
            return place(source, parent, source.getName());
        } catch (AtomicMoveNotSupportedException e) {
            return copyAndDelete(source, parent); // on another disk
        }
    }

    static File copyAndDelete(File source, File parent) throws IOException {
        File partial = partial(parent);
        File target;
        try {
            copyAll(source, partial);
            if (!same(source, partial)) {
                throw new IOException("The copy is not complete, nothing was moved");
            }
            target = place(partial, parent, source.getName());
        } catch (IOException | RuntimeException e) {
            deleteAll(partial);
            throw e;
        }
        try {
            deleteAll(source);
        } catch (IOException e) {
            throw new IOException("It was copied, but the original could not be removed", e);
        }
        return target;
    }

    private static void copyAll(File source, File target) throws IOException {
        if (Files.isSymbolicLink(source.toPath())) {
            throw new IOException("A link can not be moved");
        }
        if (!source.isDirectory()) {
            Files.copy(source.toPath(), target.toPath(), StandardCopyOption.COPY_ATTRIBUTES);
            return;
        }
        if (!target.mkdir()) {
            throw new IOException("Could not write in this folder");
        }
        for (String name : names(source)) {
            copyAll(new File(source, name), new File(target, name));
        }
    }

    private static String[] names(File folder) throws IOException {
        String[] names = folder.list();
        if (names == null) {
            throw new IOException("This folder can not be read");
        }
        Arrays.sort(names);
        return names;
    }

    /** Compare the names and the contents. */
    static boolean same(File a, File b) throws IOException {
        if (a.isDirectory()) {
            String[] names = names(a);
            if (!b.isDirectory() || !Arrays.equals(names, names(b))) {
                return false;
            }
            for (String name : names) {
                if (!same(new File(a, name), new File(b, name))) {
                    return false;
                }
            }
            return true;
        }
        if (a.length() != b.length()) {
            return false;
        }
        try (InputStream first = new java.io.BufferedInputStream(new java.io.FileInputStream(a), 1 << 16);
             InputStream second = new java.io.BufferedInputStream(new java.io.FileInputStream(b), 1 << 16)) {
            int value;
            do {
                value = first.read();
                if (value != second.read()) {
                    return false;
                }
            } while (value >= 0);
            return true;
        }
    }

    /** Never follow the links. */
    private static void deleteAll(File file) throws IOException {
        if (!Files.exists(file.toPath(), java.nio.file.LinkOption.NOFOLLOW_LINKS)) {
            return;
        }
        Files.walkFileTree(file.toPath(), new SimpleFileVisitor<Path>() {
            @Override
            public FileVisitResult visitFile(Path path, BasicFileAttributes attributes) throws IOException {
                Files.delete(path);
                return FileVisitResult.CONTINUE;
            }

            @Override
            public FileVisitResult postVisitDirectory(Path path, IOException e) throws IOException {
                if (e != null) {
                    throw e;
                }
                Files.delete(path);
                return FileVisitResult.CONTINUE;
            }
        });
    }

    interface Progress {
        void onBytes(long copied);
    }

    /** Copy exactly size bytes. */
    static void copy(InputStream in, OutputStream out, long size) throws IOException {
        copy(in, out, size, null);
    }

    /** Copy exactly size bytes, optionally reporting cumulative bytes written. */
    static void copy(InputStream in, OutputStream out, long size, Progress progress) throws IOException {
        byte[] buffer = new byte[1 << 16];
        long done = 0;
        while (size > 0) {
            int count = in.read(buffer, 0, (int) Math.min(buffer.length, size));
            if (count < 0) {
                throw new EOFException("The transfer was interrupted");
            }
            out.write(buffer, 0, count);
            size -= count;
            done += count;
            if (progress != null) {
                progress.onBytes(done);
            }
        }
    }

    /** Read a line, without reading anything after it. Return null at the end. */
    static String readLine(InputStream in, int max) throws IOException {
        java.io.ByteArrayOutputStream line = new java.io.ByteArrayOutputStream();
        for (;;) {
            int b = in.read();
            if (b < 0) {
                return null;
            }
            if (b == '\n') {
                return new String(line.toByteArray(), java.nio.charset.StandardCharsets.UTF_8);
            }
            if (line.size() >= max) {
                throw new IOException("Too long line");
            }
            line.write(b);
        }
    }
}
