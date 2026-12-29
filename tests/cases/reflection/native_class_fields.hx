class Main {
    static function main() {
        trace(Type.getClassFields(Date), Type.getClassFields(EReg));
        trace(Type.getClassFields(haxe.io.Bytes));
        trace(Type.getInstanceFields(haxe.io.Bytes));
    }
}
