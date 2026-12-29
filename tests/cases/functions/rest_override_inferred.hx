import haxe.Rest;
class Parent {
    public function new() {}
    public function collect(xs):Rest<Int> return xs;
    public function other(...xs:String):Rest<String> return xs;
}
class Child extends Parent {
    override public function collect(...ys:Int):Rest<Int> return super.collect(...ys);
    override public function other(ys):Rest<String> return super.other(...ys);
}
class Main {
    static function main() {
        var item = new Child();
        var base:Parent = item;
        Sys.println(base.collect());
        Sys.println(item.collect(2, 3));
        Sys.println(item.other());
        Sys.println(item.other("red", "blue"));
    }
}
