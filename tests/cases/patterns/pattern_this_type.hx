enum Box { Wrap(s:String); }
class Main {
    function test(box:Box) {
        switch box {
            case Wrap(this):
            case _:
        }
    }
    static function main() Sys.println(42);
}
