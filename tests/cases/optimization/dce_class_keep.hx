@:dce class Subject {
    public var dead = 4;
    public function new() {}
    public function used() return 1;
    public function unused() return 2;
    @:keep public function saved() return 3;
    public static function extra() return 4;
}
@:keepSub class Base { public function new() {} }
@:dce class Child extends Base { public function other() return 7; }
class Main {
    static function main() {
        var o = new Subject();
        var d:Dynamic = o, c:Dynamic = Subject;
        trace(o.used(), d.saved(), d.unused == null, d.dead == null, c.extra == null);
        var child:Dynamic = new Child();
        trace(child.other());
    }
}
