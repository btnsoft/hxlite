class Main {
    @:pure public function foo() Sys.println("effect");
    static function main() {
        var v:Main = null;
        try v.foo() catch(e:Dynamic) Sys.println("caught");
        Sys.println("end");
    }
}
