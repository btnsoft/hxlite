class Base {
    public function new() {}
    @:pure public function method() Sys.println("base");
}
class Sub extends Base {
    override public function method() Sys.println("derived");
}
class Main {
    static function main() {
        var b:Base = new Sub();
        b.method();
        new Sub().method();
        Sys.println("ok");
    }
}
