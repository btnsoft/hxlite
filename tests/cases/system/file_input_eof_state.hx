import sys.io.*;
import haxe.io.*;
class Main {
    static function main() {
        var path = "input.txt";
        File.saveContent(path, "abcdef");
        var f = File.read(path);
        var b = Bytes.alloc(12);
        Sys.println(f.readBytes(b,0,10));
        Sys.println(f.eof());
        try f.readBytes(b,0,0) catch (e:Eof) Sys.println("eof");
        Sys.println(f.eof());
        f.seek(1, SeekBegin);
        Sys.println(f.eof());
        f.close();
        Sys.println(f.eof());
        var other = File.read(path);
        try f.readByte() catch (e:Eof) Sys.println("closed");
        f.close();
        Sys.println(other.readByte());
        other.close();
        sys.FileSystem.deleteFile(path);
    }
}
