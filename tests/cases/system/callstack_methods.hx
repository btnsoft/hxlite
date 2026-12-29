import haxe.CallStack; import haxe.ds.GenericStack;
class Main { static function main() {
 var x:CallStack = [FilePos(null, "a", 1), Method("C", "f"), LocalFunction(3)]; trace(x.toString()); trace(x.length, x[1], x.copy().length, x.subtract(x).length);
 var s = new GenericStack<Int>(); s.add(1); trace(Type.getClassName(Type.getClass(s)), Type.getClassName(Type.getClass(s.head)));
 var a:haxe.extern.AsVar<String> = "abc"; trace(a.length, a.toUpperCase());
} }
