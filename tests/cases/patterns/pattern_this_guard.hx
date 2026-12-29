class Main {
    function new() {}
    function same(other:Main):Bool {
        return switch other {
            case candidate if (candidate == this): true;
            case _: false;
        }
    }
    static function main() {
        var a = new Main();
        Sys.println(a.same(a));
        Sys.println(a.same(new Main()));
    }
}
