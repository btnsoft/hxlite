import haxe.ds.Vector;

class Main {
    static function main() {
        var source = Vector.fromArrayCopy([1, 2, 3, 4]);
        var copy = new Vector<Int>(4, 8);
        Vector.blit(source, 0, source, 1, 3);
        Sys.println(source.toArray());
        Vector.blit(source, 1, source, 0, 3);
        Sys.println(source.toArray());
        Vector.blit(source, 1, copy, 1, 2);
        Vector.blit(source, 4, copy, 4, 0);
        Sys.println(copy.toArray());
    }
}
