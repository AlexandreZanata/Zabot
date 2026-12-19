"""Build a student grade report (very repetitive code)."""


def build(students):
    lines = []
    lines.append("GRADE REPORT")
    lines.append("============")
    grand_total = 0
    grand_count = 0
    passed = []
    makeup = []
    failed = []
    for student in students:
        name = student["name"]
        grades = student["grades"]
        total = 0
        count = 0
        for grade in grades:
            total = total + grade
            count = count + 1
        if count > 0:
            average = total / count
        else:
            average = 0
        grand_total = grand_total + total
        grand_count = grand_count + count
        if average >= 7:
            status = "passed"
            passed.append(name)
        else:
            if average >= 5:
                status = "make-up exam"
                makeup.append(name)
            else:
                status = "failed"
                failed.append(name)
        average_text = str(round(average, 1))
        if "." not in average_text:
            average_text = average_text + ".0"
        lines.append(name + ": average " + average_text + " (" + status + ")")
    lines.append("------------")
    if len(passed) > 0:
        text = ""
        for i in range(len(passed)):
            if i > 0:
                text = text + ", "
            text = text + passed[i]
        lines.append("Passed (" + str(len(passed)) + "): " + text)
    else:
        lines.append("Passed (0): none")
    if len(makeup) > 0:
        text = ""
        for i in range(len(makeup)):
            if i > 0:
                text = text + ", "
            text = text + makeup[i]
        lines.append("Make-up exam (" + str(len(makeup)) + "): " + text)
    else:
        lines.append("Make-up exam (0): none")
    if len(failed) > 0:
        text = ""
        for i in range(len(failed)):
            if i > 0:
                text = text + ", "
            text = text + failed[i]
        lines.append("Failed (" + str(len(failed)) + "): " + text)
    else:
        lines.append("Failed (0): none")
    if grand_count > 0:
        grand_average = grand_total / grand_count
    else:
        grand_average = 0
    grand_average_text = str(round(grand_average, 1))
    if "." not in grand_average_text:
        grand_average_text = grand_average_text + ".0"
    lines.append("Overall average: " + grand_average_text)
    return "\n".join(lines)
