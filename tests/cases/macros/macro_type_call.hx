import haxe.macro.MacroType;
typedef Key = MacroType<[Factory.asType("Int")]>;
class Main {
    static function main() {
        var number:Key = 42;
        var item:MacroType<[Factory.record()]> = {id:number, label:"test"};
        Sys.println(item.label + " " + item.id);
        var x:MacroType<[Factory.asType("String")]> = "yes";
        Sys.println(x);
    }
}
