class Main {
    static function main() {
        var f:Int->Int = cast (x) -> x+1;
        var o:{fn:Int->Int} = {fn: cast (n) -> n*2};
        Sys.println(o.fn(f(4)));
    }
}
