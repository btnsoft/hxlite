class Root {
    public var x:Int;
    public inline function new(n:Int) x = n;
}
class Leaf extends Root {
    public var y = 2;
    public inline function new(n:Int) super(n);
}
class Parent {
    public var x = 5;
    public function new() {}
}
class Child extends Parent {
    public inline function new() super();
}
class Main {
    static function take(c:Child) Sys.println(c.x);
    static function main() {
        var a = new Leaf(40);
        Sys.println(a.x + a.y);
        take(new Child());
    }
}
