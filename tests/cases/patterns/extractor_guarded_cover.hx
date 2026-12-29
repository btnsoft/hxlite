class Main {
    static var seen:Array<Int> = [];
    static function mark<T>(i:Int, x:T):T { seen.push(i); return x; }
    static function run(n:Int, b:Bool, accept:Bool) {
        seen = [];
        var value = switch [n, b] {
            case [mark(1, _) => 1, mark(2, _) => (true | false)] if (accept): 0;
            case [mark(3, _) => k, _]: k;
        };
        Sys.println(value + "/" + seen);
    }
    static function main() {
        run(1, true, false);
        run(1, false, true);
        run(2, true, false);
    }
}
