class Main {
    static function show(f:Void->Dynamic) Sys.println(try Std.string(f()) catch (e:haxe.Exception) "EXC " + e.message);
    static function main() {
        show(() -> haxe.Resource.getString(null));
        show(() -> haxe.Resource.getBytes(null));
        show(() -> haxe.crypto.Base64.decode(null));
        show(() -> haxe.Resource.getString("missing"));
    }
}
