class Parent {
    public function new() {}
    public function label() return "parent";
}
@:generic class Main extends Parent {
    override public function label() return "child";
    @:generic static function same<T>(value:T) return value;
    static function main() {
        var p:Parent = new Main();
        Sys.println(p.label());
        Sys.println(same(4));
    }
}
