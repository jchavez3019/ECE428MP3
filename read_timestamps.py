from datetime import datetime
 
format = "%H:%M:%S.%f"

if __name__ == "__main__":

    tcpdumpfile = input("Filepath: ")

    timestamp_start = input("Enter start timestamp: ")
    timestamp_end = input("Enter end timestamp: ")

    t1 = datetime.strptime(timestamp_start, format)
    t2 = datetime.strptime(timestamp_end, format)

    file1 = open(tcpdumpfile, 'r')
    Lines = file1.readlines()

    num_bytes = 0

    for line in Lines:
        try:
            line_els = line.split(' ')
            curr_ts = datetime.strptime(line_els[0], format)

            if curr_ts > t2:
                break

            if curr_ts < t1:
                continue

            num_bytes += int(line_els[1])
        except:
            continue

    print("From ts {} to ts {}, counted {} bytes".format(timestamp_start, timestamp_end, num_bytes))
