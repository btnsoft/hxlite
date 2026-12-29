@:pure class C {
    public function new() Sys.println("init");
    @:pure(false) public function g() Sys.println("side");
}
class Main {
    static function main() {
        new C();
        new C().g();
        Sys.println("end");
    }
}
