enum State { Yes; No; }
class Main {
    static var calls = 0;
    static function read(s:State) { calls++; return s; }
    static function run(s:State, accept:Bool) {
        var a = switch s {
            case read(_) => (Yes | No) if (accept): 1;
            case _: 2;
        };
        var b = switch s {
            case read(_) => (Yes | No): 3;
        };
        Sys.println(a + b + "/" + calls);
    }
    static function main() {
        run(Yes, false);
        run(No, true);
    }
}
