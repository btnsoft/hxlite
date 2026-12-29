class Parent {
    public function new() {}
}
class Child extends Parent {
    public inline function new() {
        super();
    }
}
class Main {
    static function main() {
        var child = new Child();
    }
}
