@:generic
class Box<T:Float> {
    public function new() {}
}

class Main {
    static function main() {
        var a:Box<Int> = new Box();
        var b:Box<Float> = new Box();
        Sys.println(Type.getClassName(Type.getClass(a)));
        Sys.println(Type.getClassName(Type.getClass(b)));
    }
}
