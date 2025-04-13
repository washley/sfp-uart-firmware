import os

with open("inc/cdc_functions.h") as f:
    text = f.read()
    current_line = ""
    cmds = ""
    search = False
    for char in text:
        current_line += char
        if " cmds = {" in current_line:
            search = True
        if "};" in current_line:
            search = False

        if "\n" == char:
            if search and not current_line.lstrip().startswith("//") and len(current_line.strip()) > 0:
                cmds += current_line.lstrip()
            current_line = ""
functions = cmds.split("cdc_function_package(")
for function in functions[1:]:
    function_parts = function.split(",")
    print(function_parts[0].replace("\n","").replace("\"",""))
