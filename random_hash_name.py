import string
import random
 
def get_hash_no(filename, num_vms = 10):

    h = 0
    
    for i in range(len(filename)):
        temp = 33 * h + ord(filename[i])
        h = temp % (pow(2, 32) - 1) # unsigned int overflow 

    print("Did {} iterations on filename {} and last char {}".format(len(filename), filename, ord(filename[-1])))
    return (h % num_vms) + 1

if __name__ == "__main__":

    test_str = "CNAR70DQ0GU.txt"
    print("Testing hash no {} for string {}".format(get_hash_no(test_str, 10), test_str))

    num_characters = int(input("Enter desired length of file name (excluding the .txt characters at the end): "))

    desired_hash_no = int(input("Enter desired hash no (1 - 10): "))
    
    # using random.choices()
    # generating random strings
    res = ''.join(random.choices(string.ascii_uppercase +
                                string.digits, k=num_characters))
    
    res += ".txt"

    curr_hash_no = curr_hash_no = get_hash_no(res, 10)
    print("Initial randomized string is {} with hash no {} and length {}".format(res, curr_hash_no, len(res)))
    while (curr_hash_no != desired_hash_no):

        newChar = ''.join(random.choices(string.ascii_uppercase + string.digits, k=1))

        rand_idx = random.randint(0, num_characters - 1)

        res_list = list(res)
        res_list[rand_idx] = newChar
        res = "".join(res_list)

        curr_hash_no = get_hash_no(res, 10)
    
    # print result
    print("The final generated random string fulfilling hash no {} : ".format(curr_hash_no) + str(res))