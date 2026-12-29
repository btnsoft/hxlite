import haxe.ds.Vector;

class Main {
    static function main() {
        var data = Vector.fromArrayCopy([1, 2]);
        try Vector.blit(null, 0, data, 0, 0) catch (e:haxe.Exception) Sys.println(e.message);
        try Vector.blit(data, 0, null, 0, 0) catch (e:haxe.Exception) Sys.println(e.message);
        try Vector.blit(data, null, data, 0, 1) catch (e:haxe.Exception) Sys.println(e.message);
        try Vector.blit(data, 0, data, 0, null) catch (e:haxe.Exception) Sys.println(e.message);
        Sys.println(data.toArray());
    }
}
