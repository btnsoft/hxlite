@:dce class Provider {
    public function new() {}
    public function label() return "live";
    public function unused() return 9;
}
@:dce class Unrelated {
    public function new() {}
    public function label() return "unreachable";
}
class Main {
    static function use(p:{function label():String;}) return p.label();
    static function main() {
        var x = new Provider();
        var a:Dynamic = x, b:Dynamic = new Unrelated();
        trace(use(x), a.unused != null, b.label != null);
    }
}
