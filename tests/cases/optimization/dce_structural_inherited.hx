@:dce class Parent {
    public function new() {}
    public function number() return 1;
}
@:dce class Derived extends Parent {
    override public function number() return 2;
}
@:dce class Other {
    public function new() {}
    public function number() return 0;
}
class Main {
    static function make():{function number():Int;} return new Derived();
    static function main() {
        var d:Dynamic = new Other();
        trace(make().number(), d.number != null);
    }
}
