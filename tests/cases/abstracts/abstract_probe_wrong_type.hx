class Visitor {
    public static function read(arg:haxe.ds.Option<Flag>):Int {
        return switch arg {
            case Some(item): 42;
            case None: 0;
        }
    }
}
abstract Flag(Bool) {
    public inline function new(value:Bool) this = value;
    @:from public static function convert(n:Int) {
        return new Flag("bad");
    }
}
class Main {
    static function main() {
        var flag:Flag = 1;
        Sys.println(Visitor.read(haxe.ds.Option.Some(flag)));
    }
}
