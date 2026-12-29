class Item { public function new() {} }
class Main {
    static function show(f:Void->Dynamic) Sys.println(try Std.string(f()) catch (e:haxe.Exception) "EXC " + e.message);
    static function main() {
        show(() -> Reflect.callMethod(null,function() return 1,null));
        show(() -> Reflect.callMethod(null,function() return 1,[]));
        show(() -> Reflect.hasField(1,null));
        show(() -> Type.createInstance(Item,null) != null);
        show(() -> Type.createInstance(Item,[]) != null);
    }
}
