abstract Count(Int) from Int {
    public inline function plus(n:Int):Int return this + n;
}
class Main {
    static function main() {
        var x:Count = 5;
        Sys.println(x.plus(3));
    }
}
