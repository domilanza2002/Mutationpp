#include "ThreadBarrier.h"
#include <Errors.h>
#include <RateLaws.h>
#include <ReferenceServer.h>
#include <Species.h>
#include <TemporaryFile.h>
#include <XMLite.h>
#include <atomic>
#include <cmath>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

/** Exercise global state in isolated processes; never edit the linked backend. */
int main(int argc, char **argv)
{
    if (argc != 4)
        return 64;
    const std::string operation = argv[1];
    const int count = std::stoi(argv[2]), rounds = std::stoi(argv[3]);
    ThreadBarrier gate(count);
    std::atomic<int> defects{0};
    std::vector<std::thread> workers;
    const auto original_handler = std::get_terminate();
    std::vector<std::exception_ptr> errors(count);
    std::vector<std::size_t> element_sizes(count);
    std::mutex names_mutex;
    std::set<std::string> temporary_names;
    using Mutation::Utilities::IO::XmlElement;
    std::vector<std::unique_ptr<XmlElement>> units;
    const XmlElement reaction("<arrhenius A=\"1\" n=\"0\" Ea=\"1000\"/>");
    std::vector<std::pair<double, double>> expected(count);
    if (operation == "arrhenius")
    {
        for (int rank = 0; rank < count; ++rank)
        {
            units.push_back(std::make_unique<XmlElement>(
                rank % 2 ? "<arrhenius_units A=\"mol,cm,s,K\" E=\"kJ,mol,K\"/>"
                         : "<arrhenius_units A=\"mol,m,s,K\" E=\"J,mol,K\"/>"));
            Mutation::Kinetics::Arrhenius::setUnits(*units.back());
            const Mutation::Kinetics::Arrhenius rate(reaction, 2);
            expected[rank] = {rate.A(), rate.T()};
        }
    }
    for (int rank = 0; rank < count; ++rank)
        workers.emplace_back(
            [&, rank]
            {
                try
                {
                    gate.arrive_and_wait();
                    if (operation == "elements")
                    {
                        element_sizes[rank] = Mutation::Thermodynamics::Element::database().size();
                        return;
                    }
                    for (int i = 0; i < rounds; ++i)
                    {
                        if (operation == "errors")
                        {
                            {
                                Mutation::Error error("concurrent diagnostic");
                                error << rank;
                                Mutation::Error copy(error);
                                gate.arrive_and_wait();
                            }
                            gate.arrive_and_wait();
                            if (rank == 0 && std::get_terminate() != original_handler)
                                ++defects;
                            gate.arrive_and_wait();
                        }
                        else if (operation == "arrhenius")
                        {
                            Mutation::Kinetics::Arrhenius::setUnits(*units[rank]);
                            gate.arrive_and_wait();
                            const Mutation::Kinetics::Arrhenius rate(reaction, 2);
                            if (std::abs(rate.A() / expected[rank].first - 1.) > 1e-12 ||
                                std::abs(rate.T() / expected[rank].second - 1.) > 1e-12)
                                ++defects;
                            gate.arrive_and_wait();
                        }
                        else if (operation == "temporary")
                        {
                            Mutation::Utilities::IO::TemporaryFile file(".tmp");
                            auto &stream = file << rank;
                            stream.flush();
                            if (!stream)
                                throw std::runtime_error("Temporary file write failed");
                            const auto name = file.filename();
                            const std::lock_guard<std::mutex> lock(names_mutex);
                            if (!temporary_names.insert(name).second)
                                ++defects;
                        }
                        else if (operation == "references")
                        {
                            auto &slot = Mutation::Utilities::ReferenceServer<int, 16>::serve();
                            slot = rank;
                            gate.arrive_and_wait();
                            if (slot != rank)
                                ++defects;
                            gate.arrive_and_wait();
                        }
                    }
                }
                catch (...)
                {
                    errors[rank] = std::current_exception();
                    gate.cancel();
                }
            });
    for (auto &worker : workers)
        worker.join();
    for (const auto &error : errors)
        if (error)
        {
            try
            {
                std::rethrow_exception(error);
            }
            catch (const std::exception &e)
            {
                std::cerr << e.what() << '\n';
            }
            return 1;
        }
    if (operation == "elements")
    {
        const auto &data = Mutation::Thermodynamics::Element::database();
        std::set<std::string> names;
        for (const auto &element : data)
            names.insert(element.name());
        std::cout << "{\"operation\":\"elements\",\"workers\":" << count
                  << ",\"final_size\":" << data.size() << ",\"unique_names\":" << names.size()
                  << ",\"observed_sizes\":[";
        for (int i = 0; i < count; ++i)
            std::cout << (i ? "," : "") << element_sizes[i];
        std::cout << "]}\n";
        for (auto size : element_sizes)
            if (size != data.size())
                return 2;
        return !data.empty() && names.size() == data.size() ? 0 : 2;
    }
    std::cout << "{\"operation\":\"" << operation << "\",\"workers\":" << count
              << ",\"rounds\":" << rounds << ",\"defects\":" << defects << ",\"handler_restored\":"
              << (std::get_terminate() == original_handler ? "true" : "false") << "}\n";
    return defects == 0 ? 0 : 2;
}
