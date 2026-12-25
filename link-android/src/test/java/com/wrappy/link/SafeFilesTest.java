package com.wrappy.link;

import static org.junit.Assert.*;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.EOFException;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;

public class SafeFilesTest {
    @Rule
    public final TemporaryFolder folder = new TemporaryFolder();

    @Test
    public void namesDoNotEscape() {
        assertEquals("passwd", SafeFiles.name("../../etc/passwd"));
        assertEquals("evil.exe", SafeFiles.name("..\\evil.exe"));
        assertEquals("File", SafeFiles.name(".."));
        assertEquals("File", SafeFiles.name(""));
        assertEquals("profile", SafeFiles.name(".profile"));
        assertEquals("a_b.txt", SafeFiles.name("a\nb.txt"));
        String name = SafeFiles.name("x".repeat(500) + ".jpg");
        assertEquals(120, name.length());
        assertTrue(name.endsWith(".jpg"));
    }

    @Test
    public void pathsDoNotEscape() throws IOException {
        File root = folder.newFolder("0").getCanonicalFile();
        folder.newFolder("00");
        assertEquals(new File(root, "a/b"), SafeFiles.resolve(root, "a/b"));
        assertEquals(root, SafeFiles.resolve(root, ""));
        assertEquals(new File(root, "etc"), SafeFiles.resolve(root, "/etc"));
        Files.createSymbolicLink(new File(root, "link").toPath(), folder.getRoot().toPath());
        for (String path : new String[]{"..", "../00", "a/../../00", "link/00"}) {
            assertThrows(path, IOException.class, () -> SafeFiles.resolve(root, path));
        }
    }

    @Test
    public void copiesExactly() throws IOException {
        ByteArrayInputStream in = new ByteArrayInputStream("line\nabcdef".getBytes());
        assertEquals("line", SafeFiles.readLine(in, 10));
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        SafeFiles.copy(in, out, 3);
        assertEquals("abc", out.toString());
        assertThrows(EOFException.class, () -> SafeFiles.copy(in, out, 4));
        assertNull(SafeFiles.readLine(in, 10));
        assertThrows(IOException.class, () -> SafeFiles.readLine(new ByteArrayInputStream(new byte[20]), 10));
    }

    private static File write(File file, String text) throws IOException {
        Files.write(file.toPath(), text.getBytes());
        return file;
    }

    private static String read(File file) throws IOException {
        return new String(Files.readAllBytes(file.toPath()));
    }

    @Test
    public void nothingIsReplaced() throws IOException {
        File from = folder.newFolder("from"), to = folder.newFolder("to");
        write(new File(to, "a.txt"), "first");
        assertEquals("a (2).txt", SafeFiles.move(write(new File(from, "a.txt"), "second"), to).getName());
        assertEquals("a (3).txt", SafeFiles.move(write(new File(from, "a.txt"), ""), to).getName());
        assertEquals("first", read(new File(to, "a.txt")));
        assertEquals("second", read(new File(to, "a (2).txt")));
        assertEquals(0, from.list().length);
        assertEquals("v1.2", SafeFiles.create(to, "v1.2", true).getName());
        assertEquals("v1.2 (2)", SafeFiles.create(to, "v1.2", true).getName());
        assertEquals("a (4).txt", SafeFiles.create(to, "a.txt", false).getName());
    }

    @Test
    public void foldersAreMoved() throws IOException {
        File album = folder.newFolder("album"), to = folder.newFolder("to");
        assertTrue(new File(album, "in/empty").mkdirs());
        write(new File(album, "in/.hidden"), "x");
        assertTrue(new File(to, "album").mkdir());
        File moved = SafeFiles.move(album, to);
        assertEquals("album (2)", moved.getName());
        assertEquals("x", read(new File(moved, "in/.hidden")));
        assertTrue(new File(moved, "in/empty").isDirectory());
        assertFalse(album.exists());
        assertEquals(0, new File(to, "album").list().length);
    }

    @Test
    public void impossibleMovesChangeNothing() throws IOException {
        File album = folder.newFolder("album"), inside = new File(album, "in");
        assertTrue(inside.mkdir());
        File file = write(new File(album, "a"), "a");
        assertThrows(IOException.class, () -> SafeFiles.move(album, inside));
        assertThrows(IOException.class, () -> SafeFiles.move(album, album));
        assertThrows(IOException.class, () -> SafeFiles.move(file, album));
        assertThrows(IOException.class, () -> SafeFiles.move(file, new File(album, "missing")));
        assertThrows(IOException.class, () -> SafeFiles.move(file, file));
        assertThrows(IOException.class, () -> SafeFiles.move(new File(album, "missing"), inside));
        assertEquals("a", read(file));
        assertArrayEquals(new String[0], inside.list());
    }

    @Test
    public void anotherDiskIsCopiedThenRemoved() throws IOException {
        File album = folder.newFolder("album"), to = folder.newFolder("to");
        assertTrue(new File(album, "in").mkdir());
        write(new File(album, "in/a"), "a");
        write(new File(to, "album"), "a file");
        File moved = SafeFiles.copyAndDelete(album, to);
        assertEquals("album (2)", moved.getName());
        assertEquals("a", read(new File(moved, "in/a")));
        assertEquals("a file", read(new File(to, "album")));
        assertFalse(album.exists());
        // the original stays if it can not be copied entirely, and nothing remains
        File other = folder.newFolder("other");
        write(new File(other, "a"), "a");
        Files.createSymbolicLink(new File(other, "b").toPath(), to.toPath());
        assertThrows(IOException.class, () -> SafeFiles.copyAndDelete(other, to));
        assertEquals("a", read(new File(other, "a")));
        assertEquals(2, to.list().length);
    }

    @Test
    public void copiesAreCompared() throws IOException {
        File a = folder.newFolder("a"), b = folder.newFolder("b");
        write(new File(a, "x"), "123");
        assertFalse(SafeFiles.same(a, b));
        write(new File(b, "x"), "124");
        assertFalse(SafeFiles.same(a, b));
        write(new File(b, "x"), "123");
        assertTrue(SafeFiles.same(a, b));
    }

    @Test
    public void onlyOldPartialsAreRemoved() throws IOException {
        File to = folder.newFolder("to");
        File old = write(SafeFiles.partial(to), "x"), recent = write(SafeFiles.partial(to), "x");
        File mine = write(new File(to, ".wrappy-notes.part"), "x");
        assertTrue(old.setLastModified(1000) && mine.setLastModified(1000));
        SafeFiles.removeOldPartials(to, System.currentTimeMillis() - 60_000);
        assertFalse(old.exists());
        assertTrue(recent.exists() && mine.exists());
    }
}
