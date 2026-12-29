class Visitor {
    public static function read(arg:haxe.ds.Option<Flag>):Int {
        return switch arg {
            case Some(item): 42;
            case None: 0;
        }
    }
}
abstract Flag(Bool) {
    @:from public static function convert(n:Int) {
        return new Flag(n > 0);
    }
}
class Main {
    static function main() {
        var flag:Flag = 1;
        Sys.println(Visitor.read(haxe.ds.Option.Some(flag)));
    }
}
