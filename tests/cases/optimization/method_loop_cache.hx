class Base {
    public var n:Int;
    public function new(n:Int) this.n = n;
    public function step(x:Int):Int return x + n;
    public function other():Int return 10;
}
class Left extends Base {
    override public function step(x:Int):Int return x - n;
    override public function other():Int return 20;
}
class Right extends Base {
    override public function step(x:Int):Int return x * n;
}
class Fake {
    public function new() {}
    public function push(x:Int):Int return x + 100;
}
class Main {
    static function put(a:Dynamic, v:Int):Int return a.push(v);
    static function main() {
        var a:Array<Base> = [new Left(2),new Right(3),new Base(4),new Left(5)];
        var b = [];
        var sum = 0;
        for (i in 0...250) {
            for (u in a) {
                var n = u.step(i) + u.other();
                sum += b.push(n);
            }
        }
        Sys.println([b.length,b[0],b[998],b[999],sum]);
        var fake = new Fake();
        var c = [10,20];
        Sys.println([put(c,1),put(fake,2),put(c,3),put(fake,4),put(c,5)]);
        Sys.println(c);
        try put(null,7) catch (e:Dynamic) Sys.println("caught");
        var msg = "";
        for (i in 0...300) msg += "ç" + i;
        Sys.println(msg.length);
    }
}
