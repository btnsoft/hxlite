class Parent { public function take(...xs:Int):Void {} }
class Child extends Parent {
    override public function take(...xs:String):Void {}
}
class Main { static function main() Sys.println("unexpected"); }
